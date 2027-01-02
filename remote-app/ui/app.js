// Zirah Remote's window, driven by the Rust side (src-tauri) through Tauri.
// Dressed as Zirah itself, as USB Maker is: the look's desktop under floating
// panels, its buttons and fonts (look.js). Pages: Your Zirahs, Find & pair,
// Sign in, and the live screen (live.js).
'use strict';

// ---------------------------------------------------------------- backend
const T = window.__TAURI__;
let api = T
  ? {
      real: true,
      invoke: (cmd, args) => T.core.invoke(cmd, args),
      Channel: T.core.Channel,
      win: T.window.getCurrentWindow()
    }
  : window.ZirahMock.api();

// ---------------------------------------------------------------- state
const S = {
  info: { computer: 'macOS', theme: 'Frosted', version: '', name: 'This computer', print: '', protocol: 1, crypto: '' },
  page: 'Zirahs',
  zirahs: [],
  loaded: false,
  forgetAsk: null,
  notice: null,
  find: { stage: 'find', looking: false, looked: false, found: [], address: '', target: null, digits: '', error: null, words: null, deadline: 0, paired: null },
  conn: null,
  full: false,
  max: false,
  // A newer Zirah Remote (src-tauri/src/update.rs): the offer, then
  // stage working|done|failed, what was done, or why not
  update: { offer: null, stage: null, done: null, error: null }
};
// A connection: { zirah (as saved), stage: reaching|password|checking|code|codeChecking|waiting|live|failed
// (code: the password was right and the Zirah asks for the six numbers of a second step),
//   info (from connect), left, wrong, deadline, error, ended, go, stats, hist, panel, motion, problem, engine }

// ---------------------------------------------------------------- helpers
const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
function fmtAgo(secs) {
  if (!secs) return 'never';
  const s = Math.max(0, Date.now() / 1000 - secs);
  if (s < 90) return 'just now';
  if (s < 5400) return Math.round(s / 60) + ' minutes ago';
  if (s < 129600) return Math.round(s / 3600) + ' hours ago';
  if (s < 86400 * 45) return Math.round(s / 86400) + ' days ago';
  const d = new Date(secs * 1000);
  return `${d.getDate()} ${MONTHS[d.getMonth()]} ${d.getFullYear()}`;
}
const num = (n) => Math.round(n).toLocaleString('en-GB');
function announce(text) {
  const el = document.getElementById('announce');
  if (el) el.textContent = text;
}
const failureOf = (e) => (e && typeof e === 'object' && e.message ? e : { code: 'failed', message: 'Something went wrong', detail: String(e ?? '') });
const mac = () => S.info.computer === 'macOS';

// A Zirah's look, however the Zirah names it ("glass", "Unix Classic")
function lookOf(look) {
  const l = String(look || '').toLowerCase();
  if (l.startsWith('glass')) return 'Glass';
  if (l.startsWith('gel')) return 'Gel';
  if (l.startsWith('unix')) return 'Unix Classic';
  if (l.startsWith('gray') || l.startsWith('grey')) return 'Gray Classic';
  if (l.startsWith('mono')) return 'Mono';
  return 'Frosted';
}
// What a Zirah in that look shows: its desktop and dock, or Files where the
// desktop is only a pattern
const LOOK_SHOT = {
  Frosted: 'look/desk-frosted.jpg', Glass: 'look/desk-glass.jpg', Gel: 'look/desk-gel.jpg',
  'Unix Classic': 'look/files-unix.jpg', 'Gray Classic': 'look/files-gray.jpg', Mono: 'look/files-mono.jpg'
};

// ---------------------------------------------------------------- icons
const ICON = {
  screens: 'M3 5h18v11H3z M8 20h8 M12 16v4',
  find: 'M12 10.5a1.5 1.5 0 1 0 0 3a1.5 1.5 0 1 0 0-3z M8.2 8.2a5.4 5.4 0 0 0 0 7.6 M15.8 8.2a5.4 5.4 0 0 1 0 7.6 M5.4 5.4a9.3 9.3 0 0 0 0 13.2 M18.6 5.4a9.3 9.3 0 0 1 0 13.2',
  link: 'M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1',
  laptop: 'M5 6h14v9H5z M3 18.5h18',
  shield: 'M12 3l8 3v6c0 4.5-3.4 8.3-8 9c-4.6-.7-8-4.5-8-9V6z M9.5 12l2 2l3.5-3.5',
  shieldAlert: 'M12 3l8 3v6c0 4.5-3.4 8.3-8 9c-4.6-.7-8-4.5-8-9V6z M12 8v5 M12 16v.5',
  lock: 'M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3',
  clock: 'M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M12 7.5V12l3 2',
  key: 'M14.5 4a5.5 5.5 0 1 1-4.4 8.8L4 19v-3h2v-2h2l2.1-2.1A5.5 5.5 0 0 1 14.5 4z M16 8.5v.5',
  plus: 'M12 5v14 M5 12h14',
  check: 'M5 12l5 5L20 7',
  warn: 'M12 3l9.5 17h-19z M12 10v4 M12 17.5v.5',
  stop: 'M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8v5 M12 16v.5',
  close: 'M6 6l12 12 M18 6L6 18',
  minimize: 'M5 12h14',
  maximize: 'M6.5 6.5h11v11h-11z',
  full: 'M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5',
  unfull: 'M9 4v5H4 M15 4v5h5 M9 20v-5H4 M15 20v-5h5',
  power: 'M12 3v8 M6.3 7.2a8 8 0 1 0 11.4 0',
  signal: 'M4 19v-3 M9 19v-7 M14 19V9 M19 19V5',
  eye: 'M2 12s3.5-7 10-7s10 7 10 7s-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z',
  back: 'M20 12H5 M11 6l-6 6l6 6',
  refresh: 'M20 11a8 8 0 1 0-2.3 5.7 M20 5v6h-6',
  text: 'M5 6h14 M12 6v13 M8.5 19h7',
  motion: 'M4 12h4l2-5l4 10l2-5h4',
  prev: 'M15 6l-6 6l6 6',
  next: 'M9 6l6 6l-6 6',
  clip: 'M9 4h6v3H9z M7 5.5H5v14.5h14V5.5h-2',
  sound: 'M4 9.5h3.5L12 6v12l-4.5-3.5H4z M15.5 9.2a4 4 0 0 1 0 5.6 M18.2 6.6a7.6 7.6 0 0 1 0 10.8',
  soundOff: 'M4 9.5h3.5L12 6v12l-4.5-3.5H4z M16 9.5l5 5 M21 9.5l-5 5',
  mic: 'M12 3.5a3 3 0 0 1 3 3v4.5a3 3 0 0 1-6 0V6.5a3 3 0 0 1 3-3z M6 11a6 6 0 0 0 12 0 M12 17v3.5',
  keys: 'M3 7h18v10H3z M6.5 10.5h.01 M10 10.5h.01 M13.5 10.5h.01 M17 10.5h.01 M8 14h8',
  down: 'M12 4v11 M7 10l5 5l5-5 M5 20h14',
  printer: 'M7 9V4h10v5 M5 9h14v7h-3 M8 16H5V9 M8 13h8v7H8z'
};

// ---------------------------------------------------------------- pieces
function windowButtons(k, order) {
  const w = k.c.wb;
  const items = { close: ['close', 'Close', ICON.close], minimize: ['minimize', 'Minimize', ICON.minimize], zoom: ['zoom', S.max ? 'Restore' : 'Zoom', ICON.maximize] };
  const b = (x) => {
    const [act, label, icon] = items[x];
    return `<button type="button" data-act="${act}" aria-label="${label}" class="wb" style="width:${w.size}px;height:${w.size}px;padding:0;border:${w.border};border-radius:${w.radius};background:${w.bg};box-shadow:${w.shadow};display:flex;align-items:center;justify-content:center;color:${w.glyph};">${svg(icon, 8, 'currentColor', 3.5)}</button>`;
  };
  const gap = w.size >= 15 ? 4 : 7;
  return `<div style="display:flex;gap:${gap}px;width:76px;${order[0] !== 'close' ? 'justify-content:flex-end;' : ''}">${order.map(b).join('')}</div>`;
}

function titleBar(k, text) {
  const { c } = k;
  const right = S.info.computer === 'Windows';
  const stripes = c.stripes && c.stripes !== 'transparent'
    ? `<div data-tauri-drag-region aria-hidden="true" style="flex-grow:1;height:11px;margin:0 8px;background:${c.stripes};"></div>` : '<span data-tauri-drag-region style="flex-grow:1"></span>';
  return `<div data-tauri-drag-region style="display:flex;align-items:center;gap:8px;height:40px;flex-shrink:0;padding:0 14px;box-sizing:border-box;background:${c.titleBg};border-bottom:${c.titleBorder};box-shadow:${c.titleShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.titleText};position:relative;z-index:3;">
      ${right ? '<span style="width:76px"></span>' : windowButtons(k, ['close', 'minimize', 'zoom'])}
      ${stripes}
      <span data-tauri-drag-region style="font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(text)}</span>
      ${stripes}
      ${right ? windowButtons(k, ['minimize', 'zoom', 'close']) : '<span style="width:76px"></span>'}
    </div>`;
}

// A Zirah's screen in its own look: a little monitor with what it shows
function zirahScreen(k, look, opts = {}) {
  const { c } = k;
  const name = lookOf(look);
  const r = c.square ? 0 : opts.small ? 7 : 10;
  const pic = `url(${LOOK_SHOT[name]}) center top / cover no-repeat, ${THEMES[name].wall}`;
  return `<div aria-hidden="true" style="position:relative;width:100%;aspect-ratio:16/10;box-sizing:border-box;border-radius:${r}px;overflow:hidden;background:${pic};${c.mono ? 'filter:grayscale(1) contrast(1.1);' : ''}
      border:${c.mono || c.classic ? '1px solid #000000' : c.dark ? '1px solid rgba(255,255,255,0.22)' : '1px solid rgba(15,23,42,0.12)'};box-shadow:${c.mono || c.classic ? 'none' : c.dark ? '0 10px 28px rgba(0,0,0,0.45)' : '0 8px 22px rgba(15,23,42,0.16)'};">
      ${opts.overlay || ''}
    </div>`;
}

// This computer and a Zirah, with the sealed line between them
function twoComputers(k, look, w = 420, live = true) {
  const { c } = k;
  const flat = c.mono || c.classic;
  const ink = c.mono ? '#000000' : c.classic ? '#111111' : c.dark ? 'rgba(255,255,255,0.88)' : '#334155';
  const body = c.mono ? '#FFFFFF' : c.classic ? '#C3C7D2' : c.dark ? 'rgba(255,255,255,0.12)' : '#E2E8F0';
  const glass = c.mono ? '#FFFFFF' : c.dark ? '#0B1220' : '#1E293B';
  const name = lookOf(look);
  const accent = c.mono ? '#000000' : c.accent;
  const h = Math.round(w * 0.42);
  return `<svg width="${w}" height="${h}" viewBox="0 0 420 176" aria-hidden="true" style="display:block;max-width:100%;">
    <defs><clipPath id="zscr"><rect x="262" y="22" width="140" height="88" rx="${flat ? 0 : 4}"/></clipPath>
      <linearGradient id="lap" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="${glass}"/><stop offset="1" stop-color="${c.dark ? '#111827' : '#0F172A'}"/></linearGradient></defs>
    <!-- this computer -->
    <rect x="22" y="40" width="128" height="80" rx="${flat ? 0 : 7}" fill="${body}" stroke="${ink}" stroke-width="${flat ? 1.5 : 1}"/>
    <rect x="29" y="47" width="114" height="66" rx="${flat ? 0 : 3}" fill="url(#lap)"/>
    <path d="M 10 124 h 152 l -10 10 h -132 z" fill="${body}" stroke="${ink}" stroke-width="${flat ? 1.5 : 1}" stroke-linejoin="round"/>
    <g transform="translate(40 56)">
      <rect width="92" height="48" rx="${flat ? 0 : 3}" fill="${c.mono ? '#FFFFFF' : '#0B1220'}"/>
      <image href="${LOOK_SHOT[name]}" x="0" y="0" width="92" height="48" preserveAspectRatio="xMidYMin slice" opacity="0.92" ${c.mono ? 'style="filter:grayscale(1)"' : ''}/>
    </g>
    <!-- the Zirah -->
    <rect x="256" y="16" width="152" height="100" rx="${flat ? 0 : 8}" fill="${body}" stroke="${ink}" stroke-width="${flat ? 1.5 : 1}"/>
    <image href="${LOOK_SHOT[name]}" x="262" y="22" width="140" height="88" preserveAspectRatio="xMidYMin slice" clip-path="url(#zscr)" ${c.mono ? 'style="filter:grayscale(1)"' : ''}/>
    <path d="M 318 116 v 16 M 296 136 h 44" stroke="${ink}" stroke-width="${flat ? 2 : 3}" stroke-linecap="round"/>
    <!-- the line -->
    <path class="${live ? 'flow' : ''}" d="M 156 74 C 200 40, 214 40, 252 62" fill="none" stroke="${accent}" stroke-width="2.4" stroke-dasharray="6 4" stroke-linecap="round" opacity="0.9"/>
    <circle cx="206" cy="48" r="17" fill="${c.mono ? '#FFFFFF' : c.dark ? '#14243D' : '#FFFFFF'}" stroke="${accent}" stroke-width="2"/>
    <g transform="translate(194 36)">${svg(ICON.lock, 24, accent, 2)}</g>
    <text x="86" y="160" text-anchor="middle" font-size="12" fill="${c.muted}" font-family="inherit">This computer</text>
    <text x="332" y="160" text-anchor="middle" font-size="12" fill="${c.muted}" font-family="inherit">Your Zirah</text>
  </svg>`;
}

// Rings going out from this computer while it looks for Zirahs
function radar(k, on, size = 104) {
  const { c } = k;
  const col = c.mono ? '#000000' : c.accent;
  return `<svg class="radar" width="${size}" height="${size}" viewBox="0 0 100 100" aria-hidden="true" style="flex-shrink:0">
    <circle cx="50" cy="50" r="46" fill="${c.mono ? '#FFFFFF' : rgba(c.mono ? '#000000' : c.accent, c.dark ? 0.12 : 0.07)}" stroke="${c.mono || c.classic ? '#000000' : rgba(col, 0.25)}" stroke-width="1"/>
    <circle cx="50" cy="50" r="30" fill="none" stroke="${rgba(col, 0.2)}" stroke-width="1"/>
    ${on ? `<circle class="wave" cx="50" cy="50" r="46" fill="none" stroke="${col}" stroke-width="2"/><circle class="wave" cx="50" cy="50" r="46" fill="none" stroke="${col}" stroke-width="2"/><circle class="wave" cx="50" cy="50" r="46" fill="none" stroke="${col}" stroke-width="2"/>` : ''}
    <g transform="translate(38 38)">${svg(ICON.laptop, 24, col, 2)}</g>
  </svg>`;
}

// A ring that empties until `deadline` (ms), out of `total` seconds
function countdown(k, deadline, total, size = 92, id = 'count') {
  const { c } = k;
  const left = Math.max(0, Math.ceil((deadline - Date.now()) / 1000));
  const r = size / 2 - 5, len = 2 * Math.PI * r;
  const from = len * (1 - left / total);
  const col = c.mono ? '#000000' : c.accent;
  return `<span style="position:relative;display:inline-flex;width:${size}px;height:${size}px;flex-shrink:0;">
    <svg width="${size}" height="${size}" viewBox="0 0 ${size} ${size}" aria-hidden="true" style="transform:rotate(-90deg)">
      <circle cx="${size / 2}" cy="${size / 2}" r="${r}" fill="none" stroke="${c.track}" stroke-width="6"/>
      <circle class="drain" cx="${size / 2}" cy="${size / 2}" r="${r}" fill="none" stroke="${col}" stroke-width="6" stroke-linecap="${c.square ? 'butt' : 'round'}"
        stroke-dasharray="${len.toFixed(1)}" style="--secs:${left}s;--len:${len.toFixed(1)}px;stroke-dashoffset:${from.toFixed(1)}px;animation-name:${left ? 'fxdrain' : 'none'};"/>
    </svg>
    <span style="position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;line-height:1;">
      <span id="${id}" data-deadline="${deadline}" style="font-size:${Math.round(size / 3.2)}px;font-weight:700;font-variant-numeric:tabular-nums;">${left}</span>
      <span style="font-size:10.5px;color:${c.muted};margin-top:2px;">seconds</span>
    </span>
  </span>`;
}
// (each ring's fxdrain starts from where it is: keyframes use the element's own offset)
(function () {
  const st = document.createElement('style');
  st.textContent = '@keyframes fxdrain { to { stroke-dashoffset: var(--len); } }';
  document.head.appendChild(st);
})();

function sealChips(k, info) {
  const g = (info && info.group) || 'X25519MLKEM768';
  const ci = (info && info.cipher) || 'AES-256-GCM';
  const ink = k.c.mono ? '#000000' : k.c.ok;
  return `<span style="display:flex;flex-wrap:wrap;gap:6px;">
    ${chip(k, `${svg(ICON.lock, 13, ink, 2.2)}TLS 1.3 · ${esc(g)}`)}
    ${chip(k, `${svg(ICON.shield, 13, ink, 2.2)}ML-DSA-65 proof checked`)}
    ${chip(k, esc(ci))}
  </span>`;
}

// ---------------------------------------------------------------- the side panel
function rail(k) {
  const { c } = k;
  const navItem = (page, icon, label, sub, on) => `<button type="button" data-act="nav" data-arg="${page}" class="row" aria-current="${on ? 'page' : 'false'}" style="display:flex;align-items:center;gap:10px;width:100%;padding:8px 10px;box-sizing:border-box;border-radius:${c.square ? 0 : 9}px;text-align:left;
      border:${on && (c.mono || c.classic) ? '1px solid ' + (c.mono ? '#000000' : '#2A2D38') : '1px solid transparent'};background:${on ? (c.mono ? '#000000' : c.selTint) : 'transparent'};color:${on && c.mono ? '#FFFFFF' : c.railText};">
      ${svg(icon, 18, on && c.mono ? '#FFFFFF' : on ? c.accent : c.railMuted, 2)}
      <span style="display:flex;flex-direction:column;gap:1px;min-width:0;flex:1;">
        <span style="font-size:13.5px;font-weight:${on ? 700 : 600};">${esc(label)}</span>
        ${sub ? `<span style="font-size:11.5px;color:${on && c.mono ? '#FFFFFF' : c.railMuted};white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(sub)}</span>` : ''}
      </span>
    </button>`;
  const n = S.zirahs.length;
  const conn = S.conn;
  const connSub = conn ? { reaching: 'Reaching it…', password: 'Signing in', checking: 'Checking the password', waiting: 'Being let in', live: 'Connected', failed: 'Didn’t connect' }[conn.stage] : '';
  const looks = LOOK_NAMES.map((name) => {
    const t = THEMES[name];
    const on = name === k.name;
    return `<button type="button" data-act="look" data-arg="${esc(name)}" aria-label="${esc(name)}" aria-pressed="${on}" title="${esc(name)}: ${esc(t.desc)}" class="look"
      style="position:relative;width:100%;height:38px;padding:0;border-radius:${c.square ? 0 : 7}px;overflow:hidden;background:url(look/look-${LOOK_KEY[name]}.jpg) center / cover no-repeat, ${t.wall};
      border:${on ? `2px solid ${c.mono ? '#000000' : c.accent}` : `1px solid ${c.dark ? 'rgba(255,255,255,0.3)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.15)'}`};box-shadow:${on && !c.mono && !c.classic ? '0 0 0 3px ' + rgba(c.accent, 0.25) : 'none'};">
    </button>`;
  }).join('');
  const print = S.info.print || '';
  return `<aside aria-label="Zirah Remote" style="display:flex;flex-direction:column;gap:18px;min-height:0;box-sizing:border-box;padding:20px 14px 16px;border-radius:${c.r}px;background:${c.railBg};border:${c.railBorder};box-shadow:${c.railShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.railText};">
    <div style="display:flex;align-items:center;gap:12px;padding:0 4px;">
      ${mark(k, 46)}
      <span style="display:flex;flex-direction:column;gap:1px;min-width:0;">
        <h1 style="font-size:23px;line-height:1.05;font-weight:700;letter-spacing:${c.mono ? 0 : '-0.02em'};">Zirah</h1>
        <span style="font-size:13px;color:${c.railMuted};font-weight:500;">Remote</span>
      </span>
    </div>
    <nav aria-label="Pages" style="display:flex;flex-direction:column;gap:4px;">
      ${navItem('Zirahs', ICON.screens, 'Your Zirahs', n ? `${n} paired` : 'None paired yet', S.page === 'Zirahs')}
      ${navItem('Find', ICON.find, 'Find & pair', 'A Zirah on this network', S.page === 'Find')}
      ${conn && S.page === 'Connect' ? navItem('Connect', ICON.link, conn.zirah.name, connSub, true) : ''}
    </nav>
    <span style="flex-grow:1"></span>
    ${updateCard(k)}
    <section aria-label="This computer" style="display:flex;flex-direction:column;gap:7px;padding:11px 12px;border-radius:${c.cr}px;background:${c.cardBg};border:${c.cardBorder};box-shadow:${c.cardShadow};">
      <span style="display:flex;align-items:center;gap:8px;min-width:0;">${svg(ICON.laptop, 16, c.mono ? '#000000' : c.accent, 2)}<span style="font-weight:600;font-size:12.5px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(S.info.name)}</span></span>
      <span style="font-size:11px;color:${c.muted};line-height:1.4;">Its key, as the Zirah lists it<br><span style="font-family:${c.monoFont};font-size:11.5px;color:${c.text};letter-spacing:0.02em;">${esc(print || '…')}</span></span>
      <span style="display:flex;align-items:center;gap:6px;font-size:10.5px;color:${c.muted};white-space:nowrap;">${svg(ICON.shield, 13, c.mono ? '#000000' : c.ok, 2.2)}X25519MLKEM768 · ML-DSA-65</span>
    </section>
    <div style="display:flex;flex-direction:column;gap:7px;">
      <span style="display:flex;align-items:baseline;gap:6px;padding:0 2px;"><span style="font-size:12px;font-weight:600;">Zirah’s looks</span><span style="font-size:11.5px;color:${c.railMuted};">· ${esc(k.name)}</span></span>
      <div role="group" aria-label="This window’s look" style="display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:6px;">${looks}</div>
    </div>
  </aside>`;
}

// A newer Zirah Remote, in the side panel: what it is, and the one button
// that downloads it, checks Zirah's two signatures and puts it to use
function updateCard(k) {
  const { c } = k;
  const U = S.update;
  if (!U.offer) return '';
  const v = U.offer.version;
  const linux = S.info.computer === 'Linux';
  const press = { replace: 'Update and restart', installer: 'Update', open: mac() ? 'Download the .dmg' : 'Download the .deb' }[U.offer.way] || 'Update';
  let body;
  if (U.stage === 'working') {
    body = `<span style="font-size:11.5px;line-height:1.45;color:${c.muted};">Downloading ${esc(v)} and checking Zirah’s signatures…</span>`;
  } else if (U.stage === 'done') {
    const d = U.done || {};
    const said = d.way === 'replace' ? `Restarting with ${v}…`
      : d.way === 'installer' ? 'The installer is starting. Zirah Remote closes so it can be replaced.'
      : mac() ? 'It’s in Downloads, and open: drag Zirah Remote into Applications, in place of this one.'
      : linux ? 'It’s in Downloads, and open in your software installer. Install it, then start Zirah Remote again.'
      : 'It’s in Downloads.';
    body = `<span role="status" style="font-size:11.5px;line-height:1.45;">${esc(said)}</span>`;
  } else {
    const e = U.stage === 'failed' && U.error
      ? `<span role="alert" style="font-size:11.5px;line-height:1.45;color:${c.mono ? '#000000' : c.dz.text};"><b style="font-weight:600;">${esc(U.error.message)}</b>${U.error.detail ? `<br>${esc(U.error.detail)}` : ''}</span>` : '';
    body = `<span style="font-size:11px;line-height:1.4;color:${c.muted};">Used only once both of Zirah’s signatures check out.</span>
      ${e}
      <span>${button(k, U.stage === 'failed' ? 'Try again' : press, 'update', 'primary', { small: true, icon: ICON.down })}</span>`;
  }
  return `<section aria-label="A newer Zirah Remote" style="display:flex;flex-direction:column;gap:7px;padding:11px 12px;border-radius:${c.cr}px;background:${c.cardBg};border:${c.cardBorder};box-shadow:${c.cardShadow};">
      <span style="display:flex;align-items:center;gap:8px;min-width:0;">${svg(ICON.down, 16, c.mono ? '#000000' : c.accent, 2.2)}<span style="font-weight:600;font-size:12.5px;">Zirah Remote ${esc(v)} is out</span></span>
      ${body}
    </section>`;
}

async function checkUpdate(again) {
  try {
    const offer = await api.invoke('update_check', { again });
    if (offer || again) {
      S.update.offer = offer || null;
      render();
    }
  } catch (e) {
    // Not now (offline, GitHub busy): asked again at the next start
    console.warn(e);
  }
}

// ---------------------------------------------------------------- page: Your Zirahs
function zirahCard(k, z) {
  const { c } = k;
  const ask = S.forgetAsk === z.id;
  const see = z.may === 'see';
  const lastSeen = `<span style="position:absolute;left:8px;bottom:8px;display:inline-flex;align-items:center;gap:6px;height:22px;padding:0 8px;border-radius:${c.square ? 0 : 11}px;background:${c.mono ? '#FFFFFF' : 'rgba(2,6,23,0.62)'};color:${c.mono ? '#000000' : '#FFFFFF'};border:${c.mono ? '1px solid #000000' : 'none'};font-size:11px;font-weight:500;-webkit-backdrop-filter:blur(6px);backdrop-filter:blur(6px);">
      <span style="width:6px;height:6px;border-radius:${c.dotR};background:${c.mono ? '#000000' : z.lastSeen && Date.now() / 1000 - z.lastSeen < 600 ? '#4ADE80' : 'rgba(255,255,255,0.55)'};"></span>Last seen ${esc(fmtAgo(z.lastSeen))}</span>`;
  const foot = ask
    ? `<span style="display:flex;flex-direction:column;gap:8px;">
        <span style="font-size:12px;line-height:1.45;color:${c.muted};">Forget it on this computer? The Zirah keeps this computer until it’s forgotten there too (Control Panel › Remote access).</span>
        <span style="display:flex;gap:8px;">${button(k, 'Forget', 'forgetYes', 'danger', { small: true, arg: z.id })}${button(k, 'Keep it', 'forgetNo', 'secondary', { small: true })}</span>
      </span>`
    : `<span style="display:flex;align-items:center;gap:8px;">${button(k, 'Connect', 'connect', 'primary', { small: true, arg: z.id, icon: ICON.link })}<span style="flex:1"></span>${button(k, 'Forget…', 'forgetAsk', 'text', { small: true, arg: z.id })}</span>`;
  return `<article class="zcard" aria-label="${esc(z.name)}" style="display:flex;flex-direction:column;gap:11px;padding:10px 10px 12px;box-sizing:border-box;border-radius:${c.cr + 2}px;background:${c.cardBg};border:${c.cardBorder};box-shadow:${c.mono || c.classic ? c.cardShadow : c.dark ? '0 10px 30px rgba(0,0,0,0.3)' : '0 1px 2px rgba(15,23,42,0.05), 0 10px 26px rgba(15,23,42,0.08)'};">
    ${zirahScreen(k, z.look, { small: true, overlay: lastSeen })}
    <span style="display:flex;flex-direction:column;gap:4px;padding:0 3px;min-width:0;">
      <span style="display:flex;align-items:center;gap:8px;min-width:0;"><span style="font-size:15px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(z.name)}</span>
        ${chip(k, see ? `${svg(ICON.eye, 12, 'currentColor', 2.2)}See only` : 'See and use', 'height:20px;font-size:11px;flex-shrink:0;')}</span>
      <span style="font-size:12px;color:${c.muted};white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(lookOf(z.look))} · ${esc(z.address || 'found on this network')}</span>
    </span>
    ${see || ask ? '' : `<span style="padding:0 3px;">${takesChoice(k, z, Array.isArray(z.rulesOff) ? z.rulesOff : [], 'card')}</span>`}
    <span style="padding:0 3px;">${foot}</span>
  </article>`;
}

// ---------------------------------------------------------------- files and pages from a Zirah (store.rs Takes)
// The person's own choice for each Zirah, under its rules (the board A13):
// Ask, each file waits for Accept and pages for Print…; Always, files go
// straight into Downloads and pages still wait; Never, this computer doesn't
// offer to take either (from the next connection; now, what comes is refused)
const TAKES = [['ask', 'Ask'], ['always', 'Always'], ['never', 'Never']];
const TAKES_SAID = {
  ask: 'You accept each file; pages wait for Print…',
  always: 'Files go straight into Downloads; pages wait for Print…',
  never: 'No files or pages come from it'
};
function takesChoice(k, z, off, where) {
  const { c } = k;
  const print = off.includes('print');
  const send = off.includes('send');
  const now = TAKES_SAID[z.fromZirah] ? z.fromZirah : 'ask';
  const label = `takes-${where}-${z.id}`;
  // (the person's own choice stays theirs: Never is never greyed, and with
  // both turned off on the Zirah only Ask and Always are)
  const seg = TAKES.map(([v, name], i) => {
    const on = now === v;
    const grey = print && send && v !== 'never';
    return `<button type="button" data-act="fromZirah" data-arg="${v}|${esc(z.id)}" role="radio" aria-checked="${on}" ${grey ? 'disabled' : ''} class="btn" style="flex:1;min-width:0;height:24px;padding:0 6px;border:none;${i ? `border-left:1px solid ${c.line};` : ''}background:${on ? (c.mono ? '#000000' : c.dark ? 'rgba(255,255,255,0.2)' : rgba(c.accent, 0.14)) : 'transparent'};color:${on && c.mono ? '#FFFFFF' : 'inherit'};font-size:11.5px;font-weight:${on ? 600 : 500};opacity:${grey ? 0.5 : 1};">${name}</button>`;
  }).join('');
  const only = 'Only its administrator can turn it back on.';
  const note = print && send ? `Turned off on this Zirah. ${only}`
    : print ? `Printing here is turned off on this Zirah. ${only} ${now === 'never' ? 'No files come from it.' : now === 'always' ? 'Files go straight into Downloads.' : 'You accept each file.'}`
    : send ? `Files from it are turned off on this Zirah. ${only} ${now === 'never' ? 'No pages come from it.' : 'Pages wait for Print…'}`
    : TAKES_SAID[now];
  return `<span style="display:flex;flex-direction:column;gap:5px;">
    <span id="${label}" style="font-size:12px;font-weight:600;">Files and pages from this Zirah</span>
    <span role="radiogroup" aria-labelledby="${label}" style="display:flex;overflow:hidden;border-radius:${c.square ? 0 : 7}px;border:1px solid ${c.mono ? '#000000' : c.line};">${seg}</span>
    <span style="font-size:11.5px;line-height:1.4;color:${c.muted};">${esc(note)}</span>
  </span>`;
}

function pageZirahs(k) {
  const { c } = k;
  if (!S.zirahs.length) {
    return `<div style="flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px;text-align:center;padding-bottom:20px;">
      ${twoComputers(k, k.name, 440, true)}
      <h2 style="font-size:22px;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};margin-top:6px;">No Zirah paired yet</h2>
      <p style="margin:0;max-width:430px;line-height:1.55;color:${c.muted};">On the Zirah, open Control Panel › Remote access (Sharing on older Zirahs) and choose <b style="color:${c.text};font-weight:600;">Pair an app</b>. It shows six numbers; then find it here and type them.</p>
      <span style="display:flex;gap:8px;margin-top:4px;">${button(k, 'Find & pair', 'nav', 'primary', { arg: 'Find', icon: ICON.find })}</span>
    </div>`;
  }
  const notice = S.notice ? banner(k, S.notice.kind || 'warn', S.notice.message, S.notice.detail) : '';
  const add = `<button type="button" data-act="nav" data-arg="Find" class="zcard" style="display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;min-height:200px;box-sizing:border-box;border-radius:${c.cr + 2}px;border:${c.dropBorder};background:${c.dropBg};color:${c.text};">
      <span style="width:44px;height:44px;border-radius:${c.dotR};display:flex;align-items:center;justify-content:center;background:${c.tileBg};border:${c.tileBorder};color:${c.tileInk};">${svg(ICON.plus, 22, 'currentColor', 2.2)}</span>
      <span style="font-weight:600;">Pair another Zirah</span>
      <span style="font-size:12px;color:${c.muted};max-width:190px;line-height:1.45;">Pair an app on the Zirah, then find it here</span>
    </button>`;
  return `${title(k, 'Your Zirahs', 'Paired with this computer, and only by their keys. Each one asks for its account’s password every time.')}
    ${notice}
    <div style="flex:1 1 auto;min-height:0;overflow:auto;margin:0 -8px;padding:4px 8px 14px;">
      <div style="display:grid;grid-template-columns:repeat(auto-fill,minmax(200px,1fr));gap:14px;">${S.zirahs.map((z) => zirahCard(k, z)).join('')}${add}</div>
    </div>`;
}

// ---------------------------------------------------------------- page: Find & pair
function foundRow(k, f) {
  const { c } = k;
  const right = f.saved
    ? `${chip(k, `${svg(ICON.check, 12, c.mono ? '#000000' : c.ok, 2.6)}Paired`, 'height:22px;font-size:11px;')}${button(k, 'Connect', 'connectFound', 'secondary', { small: true, arg: f.id })}`
    : button(k, 'Pair', 'pick', 'primary', { small: true, arg: f.id });
  return `<div class="row" style="display:flex;align-items:center;gap:12px;padding:9px 12px;border-radius:${c.ir}px;background:${c.dark ? 'rgba(255,255,255,0.05)' : c.mono || c.classic ? 'transparent' : 'rgba(255,255,255,0.7)'};border:${c.mono || c.classic ? '1px solid ' + (c.mono ? '#000000' : '#5E6373') : c.dark ? '1px solid rgba(255,255,255,0.12)' : '1px solid rgba(15,23,42,0.07)'};">
    <span style="width:58px;flex-shrink:0;">${zirahScreen(k, f.look || k.name, { small: true })}</span>
    <span style="display:flex;flex-direction:column;gap:2px;flex:1;min-width:0;">
      <span style="font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(f.savedName || f.name)}</span>
      <span style="font-size:12px;color:${c.muted};font-family:${c.monoFont};">${esc(f.address)}</span>
    </span>
    <span style="display:flex;align-items:center;gap:8px;flex-shrink:0;">${right}</span>
  </div>`;
}

function findStage(k) {
  const { c } = k;
  const F = S.find;
  const list = F.found.length
    ? F.found.map((f) => foundRow(k, f)).join('')
    : F.looking
      ? `<span style="color:${c.muted};font-size:12.5px;padding:8px 2px;">Asking this network…</span>`
      : `<span style="display:flex;flex-direction:column;gap:4px;padding:6px 2px;line-height:1.45;"><span style="font-weight:600;">No Zirah answered here</span><span style="font-size:12.5px;color:${c.muted};">A Zirah says so on the network only while Zirah Remote is on there and set to take this network (Control Panel › Remote access; Sharing on older Zirahs). Or type its address below.</span></span>`;
  const err = F.error ? banner(k, 'danger', F.error.message, F.error.detail) : '';
  return `${title(k, 'Pair with a Zirah', 'First, on the Zirah: Control Panel › Remote access › Pair an app (Sharing on older Zirahs). It shows six numbers for 5 minutes, and only then answers a computer it doesn’t know.')}
    ${err}
    ${card(k, `<div style="display:flex;gap:16px;align-items:flex-start;">
        ${radar(k, F.looking)}
        <div style="flex:1;min-width:0;display:flex;flex-direction:column;gap:8px;">
          <span style="display:flex;align-items:center;gap:8px;"><span style="font-weight:600;font-size:14px;">On this network</span><span style="flex:1"></span>${button(k, F.looking ? 'Looking…' : 'Look again', 'look4', 'text', { small: true, disabled: F.looking, icon: ICON.refresh })}</span>
          <div style="display:flex;flex-direction:column;gap:7px;max-height:186px;overflow:auto;">${list}</div>
        </div>
      </div>`, 'padding:14px 16px;flex-shrink:0;', 'On this network')}
    ${card(k, `<span style="display:flex;flex-direction:column;gap:3px;min-width:0;flex:1;">
        <label for="addr" style="font-weight:600;font-size:14px;">Or type its address</label>
        <span style="font-size:12px;color:${c.muted};">Its name or IP address, as Remote access on the Zirah shows it (Sharing on older Zirahs). Port 4741 unless it says another (<span style="font-family:${c.monoFont};">host:port</span>).</span>
      </span>
      <span style="display:flex;gap:8px;align-items:center;flex-shrink:0;">
        <input id="addr" type="text" spellcheck="false" autocomplete="off" placeholder="192.168.1.20" value="${esc(F.address)}" style="width:220px;height:34px;padding:0 11px;box-sizing:border-box;border-radius:${c.fr}px;border:${k.t.fieldBorder};background:${c.fieldBg};color:${c.fieldText};font-size:13px;font-family:${c.monoFont};">
        ${button(k, 'Next', 'typed', 'primary', { disabled: !F.address.trim(), id: 'addr-next' })}
      </span>`, 'display:flex;align-items:center;gap:16px;padding:14px 16px;flex-shrink:0;', 'Type an address')}`;
}

// The Zirah's own Pair an app card, small: where the six numbers are
function pairCardArt(k) {
  const { c } = k;
  const look = (S.find.target && S.find.target.look) || k.name;
  const cardBg = c.mono ? '#FFFFFF' : c.dark ? 'rgba(15,30,55,0.86)' : 'rgba(255,255,255,0.92)';
  const box = (i) => `<span style="width:17px;height:23px;border-radius:${c.square ? 0 : 4}px;background:${c.mono ? '#FFFFFF' : c.dark ? 'rgba(255,255,255,0.14)' : '#EEF2F7'};border:${c.mono ? '1px solid #000' : 'none'};display:flex;align-items:center;justify-content:center;font-family:${c.monoFont};font-size:12px;font-weight:600;color:${c.text};">${'482913'[i]}</span>`;
  return zirahScreen(k, look, {
    overlay: `<span style="position:absolute;inset:0;display:flex;align-items:center;justify-content:center;background:rgba(2,6,23,0.18);">
      <span style="display:flex;flex-direction:column;gap:7px;padding:11px 13px;border-radius:${c.square ? 0 : 9}px;background:${cardBg};border:${c.mono ? '1px solid #000' : 'none'};box-shadow:0 10px 30px rgba(0,0,0,0.35);color:${c.text};">
        <span style="font-size:11px;font-weight:600;">Pair an app</span>
        <span style="display:flex;gap:4px;">${[0, 1, 2].map(box).join('')}<span style="width:4px"></span>${[3, 4, 5].map(box).join('')}</span>
        <span style="font-size:9.5px;color:${c.muted};">Works once · 4:52 left</span>
      </span>
    </span>`
  });
}

function numbersStage(k) {
  const { c } = k;
  const F = S.find;
  const tgt = F.target || {};
  const d = F.digits.padEnd(6, ' ');
  const box = (i) => `<input class="digit" id="d${i}" data-i="${i}" inputmode="numeric" autocomplete="one-time-code" aria-label="Number ${i + 1} of 6" maxlength="1" value="${esc(d[i].trim())}"
      style="width:46px;height:58px;box-sizing:border-box;text-align:center;border-radius:${c.square ? 0 : 10}px;border:${d[i].trim() ? `2px solid ${c.mono ? '#000000' : c.accent}` : k.t.fieldBorder};background:${c.fieldBg};color:${c.fieldText};font-family:${c.monoFont};font-size:26px;font-weight:500;box-shadow:${c.mono || c.classic ? 'none' : d[i].trim() ? '0 0 0 3px ' + rgba(c.accent, 0.16) : 'none'};">`;
  const err = F.error ? banner(k, 'danger', F.error.message, F.error.detail) : '';
  return `${title(k, 'Type the six numbers', `The ones Pair an app shows on ${tgt.name || 'the Zirah'}’s screen. They work once, for 5 minutes.`)}
    ${err}
    <div style="flex:1;min-height:0;display:grid;grid-template-columns:minmax(0,0.9fr) minmax(0,1.1fr);gap:22px;align-items:center;">
      <div style="display:flex;flex-direction:column;gap:8px;">${pairCardArt(k)}<span style="font-size:11.5px;color:${c.muted};text-align:center;">On the Zirah: Control Panel › Remote access › Pair an app (Sharing on older Zirahs)</span></div>
      <div style="display:flex;flex-direction:column;gap:14px;align-items:flex-start;">
        <div role="group" aria-label="The six numbers" style="display:flex;gap:7px;align-items:center;">${[0, 1, 2].map(box).join('')}<span style="width:8px;height:3px;border-radius:2px;background:${c.line};margin:0 3px;"></span>${[3, 4, 5].map(box).join('')}</div>
        ${chip(k, `${svg(ICON.link, 13, 'currentColor', 2.2)}Pairing with <span style="font-family:${c.monoFont};">${esc(tgt.address || '')}</span>`)}
        <span style="font-size:12px;line-height:1.5;color:${c.muted};max-width:330px;">The numbers never cross the line: both sides prove they know them (SPAKE2), inside a seal of TLS 1.3 with X25519MLKEM768.</span>
      </div>
    </div>`;
}

function checkingStage(k, text, sub) {
  const { c } = k;
  return `<div style="flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px;text-align:center;">
    ${spinner(44, c.mono ? '#000000' : c.accent)}
    <span style="font-size:17px;font-weight:600;">${esc(text)}</span>
    <span style="max-width:420px;font-size:12.5px;line-height:1.5;color:${c.muted};">${esc(sub)}</span>
  </div>`;
}

function wordsStage(k) {
  const { c } = k;
  const F = S.find;
  const tgt = F.target || {};
  const words = (F.words && F.words.words) || [];
  const tile = (w, i) => `<span class="word" style="display:flex;flex-direction:column;align-items:center;gap:4px;padding:14px 10px 12px;border-radius:${c.cr}px;background:${c.mono ? '#FFFFFF' : c.dark ? 'rgba(96,165,250,0.14)' : rgba(c.accent, 0.08)};border:${c.mono || c.classic ? '1px solid #000000' : c.dark ? '1px solid rgba(255,255,255,0.18)' : '1px solid ' + rgba(c.accent, 0.18)};">
      <span style="font-size:11px;color:${c.muted};font-weight:600;">${i + 1}</span>
      <span style="font-size:24px;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.01em'};color:${c.mono ? '#000000' : c.dark ? '#FFFFFF' : c.text};">${esc(w)}</span>
    </span>`;
  return `${title(k, 'Do these match the words on your Zirah?', `${tgt.name || 'The Zirah'} shows four words too. If they’re the same, press Pair there. If they aren’t, press Don’t pair: someone may be in between.`)}
    <div style="display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:10px;flex-shrink:0;">${words.map(tile).join('')}</div>
    ${card(k, `${countdown(k, F.deadline, 30, 84)}
      <span style="display:flex;flex-direction:column;gap:5px;flex:1;min-width:0;">
        <span style="font-weight:600;font-size:14.5px;">Waiting for Pair on ${esc(tgt.name || 'the Zirah')}</span>
        <span style="font-size:12.5px;line-height:1.5;color:${c.muted};">The person at the Zirah has 30 seconds. Then both sides keep the other’s keys, and from then on only these two computers can open this line.</span>
        <span style="margin-top:4px;">${sealChips(k, F.words)}</span>
      </span>`, 'display:flex;align-items:center;gap:18px;padding:14px 18px;flex-shrink:0;', 'Waiting for Pair')}`;
}

function doneStage(k) {
  const { c } = k;
  const p = S.find.paired || {};
  return `<div style="flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:12px;text-align:center;">
    <span style="width:72px;height:72px;border-radius:${c.dotR};display:flex;align-items:center;justify-content:center;background:${c.okTint};border:${c.okRing};">
      <svg width="38" height="38" viewBox="0 0 24 24" fill="none" stroke="${c.mono ? '#000000' : c.ok}" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path class="tick" d="M5 12l5 5L20 7"/></svg>
    </span>
    <h2 style="font-size:22px;font-weight:600;">Paired with ${esc(p.name || 'your Zirah')}</h2>
    <span style="font-size:12.5px;color:${c.muted};">Its key <span style="font-family:${c.monoFont};color:${c.text};">${esc(p.print || '')}</span></span>
    <p style="margin:0;max-width:440px;line-height:1.55;color:${c.muted};">From now on this computer reaches it by its keys, and only it. Each time you connect, it asks for the password of your account there.</p>
    <span style="display:flex;gap:8px;margin-top:6px;">${button(k, 'Your Zirahs', 'nav', 'secondary', { arg: 'Zirahs' })}${button(k, 'Connect now', 'connect', 'primary', { arg: p.id, icon: ICON.link })}</span>
  </div>`;
}

function pageFind(k) {
  return { find: findStage, numbers: numbersStage, checking: (kk) => checkingStage(kk, 'Checking the numbers…', 'Sealed with TLS 1.3 and X25519MLKEM768 before anything is said. The numbers themselves never cross the line.'), words: wordsStage, done: doneStage }[S.find.stage](k);
}

// ---------------------------------------------------------------- page: Sign in
function questionArt(k) {
  // The question on the Zirah's screen while someone there is asked
  const { c } = k;
  const z = S.conn.zirah;
  const bg = c.mono ? '#FFFFFF' : c.dark ? 'rgba(15,30,55,0.9)' : 'rgba(255,255,255,0.94)';
  const pill = (t, on) => `<span style="height:18px;padding:0 9px;border-radius:${c.square ? 0 : 9}px;display:inline-flex;align-items:center;font-size:9.5px;font-weight:600;background:${on ? (c.mono ? '#000' : c.accent) : c.mono ? '#FFF' : 'rgba(15,23,42,0.08)'};color:${on ? '#FFFFFF' : c.text};border:${c.mono ? '1px solid #000' : 'none'};">${t}</span>`;
  return zirahScreen(k, z.look, {
    overlay: `<span style="position:absolute;inset:0;display:flex;align-items:center;justify-content:center;background:rgba(2,6,23,0.2);">
      <span style="display:flex;flex-direction:column;gap:6px;padding:10px 12px;border-radius:${c.square ? 0 : 9}px;background:${bg};box-shadow:0 10px 30px rgba(0,0,0,0.35);color:${c.text};max-width:70%;">
        <span style="font-size:10.5px;font-weight:600;">Let ${esc(S.info.name)} in?</span>
        <span style="font-size:9px;color:${c.muted};">It signed in with your password, from another computer.</span>
        <span style="display:flex;gap:5px;justify-content:flex-end;">${pill('Don’t', false)}${pill('Let in', true)}</span>
      </span>
    </span>`
  });
}

// How the line goes, for "This connection": straight to the Zirah over UDP or
// TCP 443, or through the relay its company runs (CONTRACT.md "Through a relay")
function wayWords(k, info) {
  const { c } = k;
  const note = (t) => ` <span style="color:${c.muted};font-weight:400;">(${t})</span>`;
  if (info.path === 'relay' || info.path === 'relay-tcp') {
    const name = info.relay ? ` (${esc(info.relay)})` : '';
    return `Through the relay${name}${info.path === 'relay-tcp' ? note('over TCP port 443') : ''}`;
  }
  return info.path === 'tcp' ? `TCP port 443${note('nothing came back over UDP in time')}` : 'UDP';
}

// Where the page says the Zirah was reached: its address, or its relay
function reachedAt(info, z) {
  if (info && info.relay && (info.path === 'relay' || info.path === 'relay-tcp')) return `through the relay (${info.relay})`;
  return (info && info.address) || z.address || '';
}

function pageConnect(k) {
  const { c } = k;
  const C = S.conn;
  const z = C.zirah;
  const info = C.info;
  const left = `<div style="display:flex;flex-direction:column;gap:10px;min-width:0;">
      ${C.stage === 'waiting' ? questionArt(k) : zirahScreen(k, z.look)}
      <span style="display:flex;flex-direction:column;gap:2px;padding:0 2px;">
        <span style="font-size:16px;font-weight:600;">${esc((info && info.name) || z.name)}</span>
        <span style="font-size:12px;color:${c.muted};font-family:${c.monoFont};">${esc(reachedAt(info, z))}</span>
      </span>
      ${info ? sealChips(k, info) : ''}
    </div>`;
  let right = '';
  if (C.stage === 'reaching') {
    right = `<div style="display:flex;flex-direction:column;gap:12px;">
      <span style="height:44px;display:flex;align-items:center;">${spinner(36, c.mono ? '#000000' : c.accent)}</span>
      <h2 style="font-size:21px;font-weight:600;">Reaching ${esc(z.name)}…</h2>
      <p style="margin:0;line-height:1.55;color:${c.muted};">By the keys kept when you paired. It answers no other computer, and this one talks to no other Zirah under its name.</p>
    </div>`;
  } else if (C.stage === 'password' || C.stage === 'checking') {
    const wrong = C.wrong ? banner(k, 'danger', 'That isn’t the password', C.left != null ? `${C.left} ${C.left === 1 ? 'try' : 'tries'} left on this connection.` : '')
      : C.backRefused ? banner(k, 'warn', 'The Zirah no longer keeps your session', 'The line was down longer than it waits, or it restarted. Your apps there are as you left them: sign in again.') : '';
    const busy = C.stage === 'checking';
    right = `<form id="signin" style="display:flex;flex-direction:column;gap:12px;margin:0;" autocomplete="off">
      <h2 style="font-size:21px;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.01em'};">Sign in to ${esc((info && info.name) || z.name)}</h2>
      <p style="margin:0;line-height:1.55;color:${c.muted};">With the password of your account on the Zirah. It goes sealed, and only the Zirah checks it.</p>
      ${wrong}
      <label for="password" style="font-size:12px;font-weight:600;margin-top:2px;">The account’s password</label>
      <span style="display:flex;gap:8px;">
        <input id="password" type="password" autocomplete="off" spellcheck="false" ${busy ? 'disabled' : ''} style="flex:1;min-width:0;height:38px;padding:0 12px;box-sizing:border-box;border-radius:${c.fr}px;border:${k.t.fieldBorder};background:${c.fieldBg};color:${c.fieldText};font-size:14px;">
        ${button(k, busy ? 'Checking…' : 'Sign in', 'signIn', 'primary', { id: 'signin-btn', disabled: busy, style: 'height:38px;' })}
      </span>
      <span style="display:flex;gap:7px;align-items:flex-start;font-size:11.5px;line-height:1.5;color:${c.muted};">${svg(ICON.lock, 14, c.mono ? '#000000' : c.ok, 2, 'style="flex-shrink:0;margin-top:1px"')}<span>The Zirah has proved it’s the one you paired with (its ML-DSA-65 signature checked) before the password is sent.</span></span>
    </form>`;
  } else if (C.stage === 'code' || C.stage === 'codeChecking') {
    // The second step (CONTRACT.md "A second step"): six numbers from an
    // authenticator app on the person's phone, set up on the Zirah
    const busy = C.stage === 'codeChecking';
    const wrong = C.codeWrong ? banner(k, 'danger', 'Those aren’t the numbers', `${C.left != null ? `${C.left} ${C.left === 1 ? 'try' : 'tries'} left on this connection. ` : ''}If they keep failing, check that your phone’s clock is right.`) : '';
    right = `<form id="code-form" style="display:flex;flex-direction:column;gap:12px;margin:0;" autocomplete="off">
      <span style="display:flex;align-items:center;gap:6px;font-size:12px;color:${c.muted};">${svg(ICON.check, 13, c.mono ? '#000000' : c.ok, 2.4)}<span>The password is right · step 2 of 2</span></span>
      <h2 style="font-size:21px;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.01em'};">Six numbers from your phone</h2>
      <p style="margin:0;line-height:1.55;color:${c.muted};">Open the authenticator app you set up for ${esc((info && info.name) || z.name)} and type the six numbers it shows now. They change every 30 seconds.</p>
      ${wrong}
      <label for="code" style="font-size:12px;font-weight:600;margin-top:2px;">Six numbers from your phone</label>
      <input id="code" type="text" inputmode="numeric" autocomplete="one-time-code" maxlength="7" spellcheck="false" placeholder="000 000" ${busy ? 'disabled' : ''} style="width:190px;height:44px;padding:0 14px;box-sizing:border-box;border-radius:${c.fr}px;border:${k.t.fieldBorder};background:${c.fieldBg};color:${c.fieldText};font-size:22px;font-family:${c.monoFont};letter-spacing:0.12em;">
      <span style="display:flex;gap:8px;margin-top:2px;">
        ${button(k, 'Cancel', 'disconnect', 'secondary', { style: 'height:36px;' })}
        ${button(k, busy ? 'Checking…' : 'Sign in', 'sendCode', 'primary', { id: 'code-btn', disabled: busy, style: 'height:36px;' })}
      </span>
      <span style="display:flex;gap:7px;align-items:flex-start;font-size:11.5px;line-height:1.5;color:${c.muted};">${svg(ICON.lock, 14, c.mono ? '#000000' : c.ok, 2, 'style="flex-shrink:0;margin-top:1px"')}<span>Each set of numbers works once. The Zirah keeps the secret behind them; nothing about it is kept here.</span></span>
    </form>`;
  } else if (C.stage === 'waiting') {
    right = `<div style="display:flex;flex-direction:column;gap:14px;">
      <h2 style="font-size:21px;font-weight:600;">Someone at the Zirah is being asked</h2>
      <p style="margin:0;line-height:1.55;color:${c.muted};">The password is right. Someone is using ${esc(z.name)} now, so it asks them on its screen whether to let ${esc(S.info.name)} in.</p>
      <span style="display:flex;align-items:center;gap:16px;">${countdown(k, C.deadline, C.waitTotal || 30, 88)}<span style="font-size:12.5px;line-height:1.5;color:${c.muted};max-width:220px;">They have ${C.waitTotal || 30} seconds. If nobody answers, nothing happens there.</span></span>
    </div>`;
  } else if (C.stage === 'failed') {
    const e = C.error || {};
    const danger = e.code === 'key-changed' || e.code === 'bad-proof';
    right = `<div style="display:flex;flex-direction:column;gap:12px;">
      <span style="width:52px;height:52px;border-radius:${c.dotR};display:flex;align-items:center;justify-content:center;background:${danger ? c.dz.soft : c.warn.bg};border:${danger ? c.dz.border : c.warn.border};">${svg(danger ? ICON.shieldAlert : ICON.warn, 28, danger ? c.dz.icon : c.warn.icon, 2)}</span>
      <h2 style="font-size:21px;font-weight:600;">${esc(e.message || 'Couldn’t connect')}</h2>
      ${e.detail ? `<p style="margin:0;line-height:1.55;color:${c.muted};">${esc(e.detail)}</p>` : ''}
      ${danger ? `<span style="font-size:12px;line-height:1.5;color:${c.muted};">Zirah Remote never connects anyway: there’s no button for it.</span>` : ''}
      <span style="display:flex;gap:8px;margin-top:4px;">${button(k, 'Your Zirahs', 'nav', 'secondary', { arg: 'Zirahs' })}${danger || e.code === 'not-paired' ? '' : button(k, 'Try again', 'connect', 'primary', { arg: z.id })}</span>
    </div>`;
  }
  return `<div style="flex:1;min-height:0;display:grid;grid-template-columns:minmax(0,0.95fr) minmax(0,1.05fr);gap:28px;align-items:center;">${left}${right}</div>`;
}

// ---------------------------------------------------------------- page: live
function spark(k, values, w = 92, h = 22, col) {
  if (values.length < 2) return '';
  const max = Math.max(...values, 1), min = 0;
  const pts = values.map((v, i) => `${(i / (values.length - 1) * w).toFixed(1)},${(h - 2 - (v - min) / (max - min) * (h - 4)).toFixed(1)}`).join(' ');
  return `<svg width="${w}" height="${h}" viewBox="0 0 ${w} ${h}" aria-hidden="true" style="flex-shrink:0"><polyline points="${pts}" fill="none" stroke="${col}" stroke-width="1.6" stroke-linejoin="round" stroke-linecap="round"/></svg>`;
}

function liveBar(k) {
  const { c } = k;
  const C = S.conn;
  const g = C.go || {};
  const st = C.stats || {};
  const rtt = st.rttMs != null ? st.rttMs : null;
  const p = k.c.pop;
  const bg = c.mono ? '#FFFFFF' : c.dark ? 'rgba(11,24,46,0.78)' : c.classic ? p.bg : k.name === 'Gel' ? 'rgba(250,251,253,0.94)' : 'rgba(255,255,255,0.78)';
  const fg = c.dark ? '#FFFFFF' : c.text;
  const small = (label, act, icon, opts = {}) => `<button type="button" data-act="${act}" ${opts.arg != null ? `data-arg="${esc(opts.arg)}"` : ''} aria-label="${esc(label)}" title="${esc(label)}" class="btn" aria-pressed="${!!opts.on}" style="height:28px;padding:0 ${opts.text ? 10 : 7}px;display:inline-flex;align-items:center;gap:6px;border-radius:${c.square ? 0 : 7}px;border:${c.mono || c.classic ? '1px solid ' + (c.mono ? '#000000' : '#2A2D38') : 'none'};background:${opts.on ? (c.mono ? '#000000' : c.dark ? 'rgba(255,255,255,0.2)' : rgba(c.accent, 0.12)) : 'transparent'};color:${opts.on && c.mono ? '#FFFFFF' : opts.danger ? (c.mono ? '#000000' : c.dark ? '#FCA5A5' : c.danger) : fg};font-size:12px;font-weight:600;">${svg(icon, 15, 'currentColor', 2.1)}${opts.text ? esc(opts.text) : ''}</button>`;
  const sep = `<span style="width:1px;height:18px;background:${c.line};margin:0 2px;"></span>`;
  return `<div id="livebar" class="livebar ${C.barAway && !C.panel ? 'away' : ''}" role="toolbar" aria-label="This connection" style="position:absolute;top:10px;left:50%;transform:translateX(-50%);z-index:5;display:flex;align-items:center;gap:4px;padding:5px 6px 5px 10px;border-radius:${c.square ? 0 : 12}px;background:${bg};border:${p.border};box-shadow:${p.shadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${fg};white-space:nowrap;">
    ${mark(k, 18)}
    <span style="font-weight:600;font-size:12.5px;margin:0 4px 0 2px;max-width:180px;overflow:hidden;text-overflow:ellipsis;">${esc((C.info && C.info.name) || C.zirah.name)}</span>
    ${g.can === 'see' ? chip(k, `${svg(ICON.eye, 12, 'currentColor', 2.2)}See only`, 'height:22px;font-size:11px;') : ''}
    ${endsSoon(C) ? `<span id="endschip" role="timer" aria-live="off" title="This Zirah ends sessions after a time its owner set">${chip(k, `${svg(ICON.clock, 12, 'currentColor', 2.2)}${esc(endsWords(C))}`, 'height:22px;font-size:11px;')}</span>` : ''}
    ${sep}
    ${small('This connection', 'panel', ICON.signal, { text: rtt != null ? rtt + ' ms' : 'Sealed', on: C.panel })}
    ${small('Sharper text', 'mode', ICON.text, { arg: 'text', on: !C.motion })}
    ${small('Smoother motion', 'mode', ICON.motion, { arg: 'motion', on: C.motion })}
    ${screenSwitch(k, small, sep)}
    ${small(S.full ? 'Leave full screen' : 'Full screen', 'full', S.full ? ICON.unfull : ICON.full)}
    ${g.can === 'use' && desk('power') ? small(mac() ? 'The Zirah’s lock and power menu (⌃⌥⌫)' : 'The Zirah’s lock and power menu (Ctrl+Alt+End)', 'power', ICON.lock) : ''}
    ${C.sound ? small(C.sound.muted ? 'Play the Zirah’s sound here' : 'Mute the Zirah’s sound here', 'sound', C.sound.muted ? ICON.soundOff : ICON.sound) : ''}
    ${g.can === 'use' && desk('mic') ? small(C.mic === 'on' ? 'Turn off this computer’s microphone on the Zirah' : C.mic === 'opening' ? 'Opening the microphone…' : 'Let the Zirah hear this computer’s microphone', 'mic', ICON.mic, { on: C.mic !== 'off' && !!C.mic, text: C.mic === 'on' ? 'Mic on' : '' }) : ''}
    ${sep}
    ${small('Disconnect', 'disconnect', ICON.power, { text: 'Disconnect', danger: true })}
    ${C.toast ? `<span style="position:absolute;top:calc(100% + 8px);left:50%;transform:translateX(-50%);padding:5px 10px;border-radius:${c.square ? 0 : 8}px;background:${bg};border:${p.border};box-shadow:${p.shadow};font-size:11.5px;">${esc(C.toast)}</span>` : ''}
  </div>`;
}

// The Zirah's screens (CONTRACT.md "Several screens"): "1 of 2" and the way
// to the others, when it has more than one and one isn't on a window here
// already (full screen on more screens). Only the screen seen is sent
function freeScreens() {
  const C = S.conn;
  if (!C || !C.screens || C.screens.length < 2) return [];
  const others = new Set((C.shown || []).slice(1).filter((s) => s >= 0));
  return C.screens.map((_, i) => i).filter((i) => !others.has(i));
}
function screenSwitch(k, small, sep) {
  const C = S.conn;
  const free = freeScreens();
  if (free.length < 2) return '';
  // (numbers only, whatever the Zirah sent)
  const at = Number.isInteger(C.shown && C.shown[0]) && C.shown[0] >= 0 ? C.shown[0] : 0;
  const count = Number(C.screens.length) | 0;
  const tip = 'Only the screen you see is sent';
  return `${sep}
    ${small('The screen before', 'screen', ICON.prev, { arg: '-1' })}
    <span title="${tip}" aria-label="Screen ${at + 1} of ${count}. ${tip}" style="font-size:12px;font-weight:600;min-width:42px;text-align:center;font-variant-numeric:tabular-nums;">${at + 1} of ${count}</span>
    ${small('The next screen', 'screen', ICON.next, { arg: '1' })}`;
}

function livePanel(k) {
  const { c } = k;
  const C = S.conn;
  if (!C.panel) return '';
  const st = C.stats || {};
  const g = C.go || {};
  const info = C.info || {};
  const e = C.engine ? C.engine.info() : {};
  const col = c.mono ? '#000000' : c.accent;
  const p = k.c.pop;
  const bg = c.mono ? '#FFFFFF' : c.dark ? 'rgba(11,24,46,0.9)' : c.classic ? p.bg : 'rgba(255,255,255,0.93)';
  const row = (label, value, extra = '') => `<span style="display:flex;align-items:center;gap:10px;min-height:22px;"><span style="width:96px;flex-shrink:0;color:${c.muted};font-size:12px;">${esc(label)}</span><span style="flex:1;min-width:0;font-size:12.5px;font-weight:500;">${value}</span>${extra}</span>`;
  const spares = st.spares == null ? '—' : st.spares === 0 ? 'none (a clean line)' : `1 for every ${st.spares}`;
  const kbps = st.sentKbps != null ? `${num(st.sentKbps)} kbit/s <span style="color:${c.muted};font-weight:400;">(aims at ${num(st.kbps || 0)})</span>` : '—';
  const hist = C.hist || { rtt: [], kbps: [] };
  return `<section id="livepanel" aria-label="This connection" style="position:absolute;top:56px;left:50%;transform:translateX(-50%);z-index:5;width:400px;max-height:calc(100% - 70px);overflow-y:auto;box-sizing:border-box;display:flex;flex-direction:column;gap:3px;padding:14px 16px;border-radius:${c.square ? 0 : 12}px;background:${bg};border:${p.border};box-shadow:${p.shadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.dark ? '#FFFFFF' : c.text};">
    <span style="display:flex;align-items:center;gap:8px;margin-bottom:6px;">${svg(ICON.shield, 18, c.mono ? '#000000' : c.ok, 2.2)}<span style="font-weight:600;font-size:14px;">This connection</span><span style="flex:1"></span><span style="font-size:11px;color:${c.muted};">sealed end to end</span></span>
    ${row('Seal', 'TLS 1.3 inside QUIC')}
    ${row('Way', wayWords(k, info))}
    ${row('Key exchange', `${esc(st.group || info.group || 'X25519MLKEM768')} <span style="color:${c.muted};font-weight:400;">(ML-KEM-768 with X25519)</span>`)}
    ${row('Proofs', `ML-DSA-65 and Ed25519 <span style="color:${c.muted};font-weight:400;">(keys kept at pairing)</span>`)}
    ${row('Cipher', esc(st.cipher || info.cipher || 'AES-256-GCM'))}
    ${C.endsAt ? row('Ends', `at ${esc(new Date(C.endsAt).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' }))} <span style="color:${c.muted};font-weight:400;">(the Zirah’s limit; sign in again then)</span>`) : ''}
    <span style="height:1px;background:${c.line};margin:7px 0;"></span>
    ${row('Round trip', st.rttMs != null ? `${esc(st.rttMs)} ms <span style="color:${c.muted};font-weight:400;">(at best ${esc(st.baseRttMs ?? '—')})</span>` : '—', spark(k, hist.rtt, 80, 20, col))}
    ${row('Speed', kbps, spark(k, hist.kbps, 80, 20, col))}
    ${row('Loss', st.loss != null ? `${Number(st.loss).toFixed(1)} %` : '—')}
    ${row('Spares', esc(spares))}
    ${row('Frames', `${esc(st.fps ?? '—')} a second${e.decoded ? ` <span style="color:${c.muted};font-weight:400;">· decoded ${esc(e.decoded)}</span>` : ''}`)}
    ${row('Encoder', esc(st.encoder || g.encoder || '—'))}
    ${row('Picture', `${esc(g.codec || '')} ${g.width ? `· ${g.width}×${g.height}` : ''}${e.tiles ? ` · ${e.tiles} sharp ${e.tiles === 1 ? 'tile' : 'tiles'}` : ''}`)}
    ${row('Sound', esc(soundNow()))}
    ${g.can === 'use' && desk('mic') ? row('Microphone', esc(C.mic === 'on' ? 'On: the Zirah hears this computer' : C.mic === 'opening' ? 'Opening…' : 'Off')) : ''}
    ${g.can === 'use' ? row('Keyboard', esc(typingAs())) : ''}
    ${g.can === 'use' && offNow().length ? row('Turned off', `${esc(offWords(offNow()))} <span style="color:${c.muted};font-weight:400;">(on the Zirah: only its administrator can turn it back on)</span>`) : ''}
    ${g.can === 'use' && S.full ? row('Shortcuts', esc(shortcutsNow())) : ''}
    ${g.can === 'use' ? `<span style="height:1px;background:${c.line};margin:7px 0;"></span>${takesChoice(k, C.zirah, offRaw(), 'panel')}` : ''}
  </section>`;
}

// ---------------------------------------------------------------- files (files.rs)
// Dropped on the window: to the Zirah's Downloads, one after another. A card
// in the corner says how far they are, with Stop
const FILE_WHY = {
  room: 'No room on the Zirah', big: 'Too big (16 GB at most)', many: 'Too many at once', locked: 'The Zirah is locked',
  off: 'The Zirah said no', short: 'Didn’t arrive whole', error: 'Didn’t go', stopped: 'Stopped', gone: 'The connection ended',
  folder: 'A folder (drop the files in it)', unreadable: 'Can’t be read here',
  ruled: 'Stopped: turned off on the Zirah'
};
const NO_FILES = {
  see: 'This connection may only see the Zirah, so files can’t go to it',
  old: 'This Zirah doesn’t take files yet (a newer Zirah does)',
  rules: 'Files to this Zirah are turned off on it. Only its administrator can turn that back on'
};
function size(n) {
  if (n < 1000) return `${n} B`;
  const u = ['kB', 'MB', 'GB', 'TB'];
  let v = n, i = -1;
  while (v >= 1000 && i < u.length - 1) { v /= 1000; i++; }
  return `${v < 10 ? v.toFixed(1) : Math.round(v)} ${u[i]}`;
}

function liveFiles(k) {
  const { c } = k;
  const C = S.conn;
  const F = C.files;
  if (!F || !F.order.length) return '';
  const p = k.c.pop;
  const bg = c.mono ? '#FFFFFF' : c.dark ? 'rgba(11,24,46,0.9)' : c.classic ? p.bg : 'rgba(255,255,255,0.93)';
  const items = F.order.map((n) => F.items[n]);
  const total = items.reduce((a, f) => a + f.size, 0) || 1;
  const sent = items.reduce((a, f) => a + (f.state === 'done' ? f.size : f.state === 'failed' ? 0 : f.sent), 0);
  const going = items.some((f) => f.state === 'waiting' || f.state === 'sending');
  const done = items.filter((f) => f.state === 'done').length;
  const failed = items.filter((f) => f.state === 'failed').length;
  const pct = Math.min(100, Math.floor(sent * 100 / total));
  const col = c.mono ? '#000000' : c.accent;
  const name = (C.info && C.info.name) || C.zirah.name;
  const title = going ? `Sending to ${name}` : failed && !done ? 'Files didn’t go' : `Sent to ${name}`;
  const sub = going ? `${done + failed + 1} of ${items.length} · ${pct}%` : `${done} in its Downloads${failed ? ` · ${failed} didn’t go` : ''}`;
  // (five at most: from the one before the one going now)
  const at = Math.max(0, items.findIndex((f) => f.state === 'waiting' || f.state === 'sending'));
  const from = Math.max(0, Math.min(at - 1, items.length - 5));
  // (once all are over, those that didn't go first)
  const shown = going ? items.slice(from, from + 5) : [...items.filter((f) => f.state === 'failed'), ...items.filter((f) => f.state !== 'failed')].slice(0, 5);
  const row = (f) => {
    const state = f.state === 'sending' ? `${size(f.sent)} of ${size(f.size)}` : f.state === 'waiting' ? 'Waiting' : f.state === 'done' ? 'Done' : FILE_WHY[f.why] || 'Didn’t go';
    const tone = f.state === 'failed' ? (c.mono ? '#000000' : c.danger) : f.state === 'done' ? (c.mono ? '#000000' : c.ok) : c.muted;
    return `<span style="display:flex;align-items:center;gap:10px;min-height:22px;"><span style="flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:12.5px;font-weight:500;">${esc(f.name)}</span><span style="flex-shrink:0;font-size:11.5px;color:${tone};">${esc(state)}</span></span>`;
  };
  return `<section id="livefiles" aria-label="Files to the Zirah" aria-live="polite" style="width:340px;box-sizing:border-box;display:flex;flex-direction:column;gap:4px;padding:12px 14px;border-radius:${c.square ? 0 : 12}px;background:${bg};border:${p.border};box-shadow:${p.shadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.dark ? '#FFFFFF' : c.text};">
    <span style="display:flex;align-items:center;gap:8px;">${svg(ICON.down, 17, failed && !going && !done ? (c.mono ? '#000000' : c.danger) : col, 2.2)}<span style="display:flex;flex-direction:column;flex:1;min-width:0;"><span style="font-weight:600;font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(title)}</span><span style="font-size:11.5px;color:${c.muted};">${esc(sub)}</span></span>
      ${going ? button(k, 'Stop', 'filesStop', 'secondary', { small: true }) : `<button type="button" data-act="filesClose" class="btn" aria-label="Close" title="Close" style="height:26px;width:26px;display:inline-flex;align-items:center;justify-content:center;border:none;background:transparent;color:inherit;border-radius:${c.square ? 0 : 6}px;">${svg(ICON.close, 13, 'currentColor', 2.2)}</button>`}</span>
    ${going ? `<span role="progressbar" aria-valuemin="0" aria-valuemax="100" aria-valuenow="${pct}" style="height:4px;margin:4px 0 2px;border-radius:${c.square ? 0 : 2}px;background:${c.line};overflow:hidden;"><span style="display:block;height:100%;width:${pct}%;background:${col};transition:width .25s;"></span></span>` : ''}
    ${shown.map(row).join('')}
    ${!going && done ? `<span style="font-size:11.5px;color:${c.muted};margin-top:2px;">On the Zirah: Downloads, in the folder named after this computer.</span>` : ''}
  </section>`;
}

// ---------------------------------------------------------------- from the Zirah (back.rs)
// Files sent from the Zirah's Files come into this computer's Downloads: a
// card in the corner says how far they are, with Stop, then Show. One that
// starts while the person isn't at this window asks first (Accept, Decline).
// Pages printed there to this computer wait on a card of their own: nothing
// opens them until Print… (Dismiss: they go)
const IN_WHY = {
  room: 'No room on this computer', big: 'Too big', short: 'Didn’t arrive whole', stopped: 'Stopped',
  error: 'Couldn’t be saved here', gone: 'The connection ended',
  mark: 'Couldn’t be marked as from elsewhere, so it wasn’t kept',
  ruled: 'Stopped: turned off on the Zirah', never: 'Refused: you chose Never for this Zirah'
};
const PRINT_WHY = {
  busy: 'Pages from the Zirah wait here already: print or dismiss them, then print again on the Zirah',
  big: 'Pages over 256 MB don’t come over', short: 'The pages didn’t arrive whole',
  room: 'There’s no room on this computer for the pages', gone: 'The connection ended before the pages came',
  error: 'The pages couldn’t be kept here',
  mark: 'The pages couldn’t be marked as from elsewhere, so they weren’t kept',
  ruled: 'Stopped: this was turned off on the Zirah.',
  never: 'Pages from this Zirah were refused: you chose Never for it'
};
const PRINT_NOW_WHY = {
  busy: 'A print window is open already: close it, then press Print… again',
  gone: 'Those pages aren’t here any more', error: 'The pages couldn’t be opened here'
};

function livePrint(k) {
  const { c } = k;
  const C = S.conn;
  const P = C.print;
  if (!P) return '';
  const p = k.c.pop;
  const bg = c.mono ? '#FFFFFF' : c.dark ? 'rgba(11,24,46,0.9)' : c.classic ? p.bg : 'rgba(255,255,255,0.93)';
  const col = c.mono ? '#000000' : c.accent;
  const name = (C.info && C.info.name) || C.zirah.name;
  return `<section id="liveprint" aria-label="Pages from the Zirah" aria-live="polite" style="width:340px;box-sizing:border-box;display:flex;flex-direction:column;gap:8px;padding:12px 14px;border-radius:${c.square ? 0 : 12}px;background:${bg};border:${p.border};box-shadow:${p.shadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.dark ? '#FFFFFF' : c.text};">
    <span style="display:flex;align-items:center;gap:8px;">${svg(ICON.printer, 17, col, 2.2)}<span style="display:flex;flex-direction:column;flex:1;min-width:0;"><span style="font-weight:600;font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(`Pages from ${name}`)}</span><span style="font-size:11.5px;color:${c.muted};overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(P.title || 'Printed on the Zirah')}</span></span></span>
    <span style="display:flex;justify-content:flex-end;gap:8px;">${button(k, 'Dismiss', 'printDismiss', 'secondary', { small: true, arg: P.n, disabled: P.opening })}${button(k, 'Print…', 'printNow', 'primary', { small: true, arg: P.n, disabled: P.opening })}</span>
  </section>`;
}

function liveIncoming(k) {
  const { c } = k;
  const C = S.conn;
  const I = C.incoming;
  if (!I || !I.order.length) return '';
  const p = k.c.pop;
  const bg = c.mono ? '#FFFFFF' : c.dark ? 'rgba(11,24,46,0.9)' : c.classic ? p.bg : 'rgba(255,255,255,0.93)';
  const items = I.order.map((n) => I.items[n]);
  const now = items.find((f) => f.state === 'coming');
  const asking = now && now.ask;
  const done = items.filter((f) => f.state === 'done');
  const failed = items.filter((f) => f.state === 'failed').length;
  const col = c.mono ? '#000000' : c.accent;
  const name = (C.info && C.info.name) || C.zirah.name;
  const pct = now ? Math.min(100, Math.floor(now.got * 100 / (now.size || 1))) : 100;
  const title = asking ? `${name} sends a file: keep it?` : now ? `From ${name}` : failed && !done.length ? `Files from ${name} didn’t come` : `From ${name}`;
  const sub = asking ? `${size(now.size)}, into Downloads once you accept it` : now ? `${size(now.got)} of ${size(now.size)} · ${pct}%` : `${done.length} in Downloads${failed ? ` · ${failed} didn’t come` : ''}`;
  const last = done[done.length - 1];
  const shown = items.slice(-5);
  const row = (f) => {
    const state = f.state === 'coming' ? (f.ask ? 'Waiting for you' : 'Coming') : f.state === 'done' ? 'In Downloads' : f.declined ? 'Declined' : IN_WHY[f.why] || 'Didn’t come';
    const tone = f.state === 'failed' ? (c.mono ? '#000000' : c.danger) : f.state === 'done' ? (c.mono ? '#000000' : c.ok) : c.muted;
    return `<span style="display:flex;align-items:center;gap:10px;min-height:22px;"><span style="flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:12.5px;font-weight:500;">${esc(f.name)}</span><span style="flex-shrink:0;font-size:11.5px;color:${tone};">${esc(state)}</span></span>`;
  };
  const close = `<button type="button" data-act="incomingClose" class="btn" aria-label="Close" title="Close" style="height:26px;width:26px;display:inline-flex;align-items:center;justify-content:center;border:none;background:transparent;color:inherit;border-radius:${c.square ? 0 : 6}px;">${svg(ICON.close, 13, 'currentColor', 2.2)}</button>`;
  return `<section id="liveincoming" aria-label="Files from the Zirah" aria-live="polite" style="width:340px;box-sizing:border-box;display:flex;flex-direction:column;gap:4px;padding:12px 14px;border-radius:${c.square ? 0 : 12}px;background:${bg};border:${p.border};box-shadow:${p.shadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.dark ? '#FFFFFF' : c.text};">
    <span style="display:flex;align-items:center;gap:8px;">${svg(ICON.down, 17, failed && !now && !done.length ? (c.mono ? '#000000' : c.danger) : col, 2.2)}<span style="display:flex;flex-direction:column;flex:1;min-width:0;"><span style="font-weight:600;font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(title)}</span><span style="font-size:11.5px;color:${c.muted};">${esc(sub)}</span></span>
      ${asking ? '' : now ? button(k, 'Stop', 'incomingStop', 'secondary', { small: true, arg: now.n }) : `${last ? button(k, 'Show', 'incomingShow', 'secondary', { small: true, arg: last.n }) : ''}${close}`}</span>
    ${asking ? `<span style="display:flex;justify-content:flex-end;gap:8px;">${button(k, 'Decline', 'incomingDecline', 'secondary', { small: true, arg: now.n })}${button(k, 'Accept', 'incomingAccept', 'primary', { small: true, arg: now.n })}</span>` : ''}
    ${now ? `<span role="progressbar" aria-valuemin="0" aria-valuemax="100" aria-valuenow="${pct}" style="height:4px;margin:4px 0 2px;border-radius:${c.square ? 0 : 2}px;background:${c.line};overflow:hidden;"><span style="display:block;height:100%;width:${pct}%;background:${col};transition:width .25s;"></span></span>` : ''}
    ${shown.map(row).join('')}
  </section>`;
}

function backNews(m) {
  const C = S.conn;
  if (!C) return;
  const name = (C.info && C.info.name) || C.zirah.name;
  if (m.type === 'printing') {
    if (m.ok) {
      C.print = { n: m.n, title: m.title || '', opening: false };
      announce(`Pages from ${name} to print: Print or Dismiss`);
    } else {
      const why = offRaw().includes('print') ? 'ruled' : m.why === 'stopped' && C.zirah.fromZirah === 'never' ? 'never' : m.why;
      toast(PRINT_WHY[why] || PRINT_WHY.error, 5000);
      announce(PRINT_WHY[why] || PRINT_WHY.error);
    }
    if (S.page === 'Live') renderLiveOver();
    return;
  }
  if (m.type === 'incoming') {
    if (!C.incoming) C.incoming = { items: {}, order: [] };
    const I = C.incoming;
    clearTimeout(I.hide);
    I.items[m.n] = { n: m.n, name: m.name, size: m.size, got: 0, state: 'coming', ask: !!m.ask };
    I.order.push(m.n);
    // (the last 50 at most)
    while (I.order.length > 50) delete I.items[I.order.shift()];
    announce(m.ask ? `${name} sends ${m.name}: accept or decline it` : `${m.name} is coming from ${name}`);
  } else if (m.type === 'incomingGot') {
    const f = C.incoming && C.incoming.items[m.n];
    if (f && f.state === 'coming') f.got = m.got;
  } else if (m.type === 'incomingDone') {
    const I = C.incoming;
    const f = I && I.items[m.n];
    if (!f) return;
    f.state = m.ok ? 'done' : 'failed';
    f.why = m.ok ? '' : offRaw().includes('send') ? 'ruled' : m.why === 'stopped' && C.zirah.fromZirah === 'never' ? 'never' : m.why;
    if (m.ok) f.got = f.size;
    announce(m.ok ? `${f.name} is in this computer’s Downloads` : `${f.name} didn’t come: ${(IN_WHY[f.why] || 'it couldn’t be saved').toLowerCase()}`);
    // (all of them here: the card goes by itself after a while, unless another comes)
    const all = I.order.map((n) => I.items[n]);
    if (all.every((x) => x.state === 'done')) I.hide = setTimeout(() => { if (S.conn === C && C.incoming === I) { C.incoming = null; renderLiveOver(); } }, 12000);
  }
  if (S.page === 'Live') renderLiveOver();
}

// The corner's cards: what comes from the Zirah above what goes to it
function liveCorner(k) {
  const inner = livePrint(k) + liveIncoming(k) + liveFiles(k);
  return inner ? `<div style="position:absolute;right:14px;bottom:14px;z-index:5;display:flex;flex-direction:column;gap:8px;align-items:flex-end;">${inner}</div>` : '';
}

// Files over the window: where they'd go, or why they can't
function liveDrop(k) {
  const { c } = k;
  const C = S.conn;
  if (!C.drag || !C.drag.on || C.ended) return '';
  const no = NO_FILES[C.drag.no];
  const col = no ? (c.mono ? '#000000' : c.warn.icon) : c.mono ? '#000000' : c.accent;
  const name = (C.info && C.info.name) || C.zirah.name;
  const n = C.drag.count || 0;
  return `<div style="position:absolute;inset:10px;z-index:6;display:flex;align-items:center;justify-content:center;pointer-events:none;border:2px dashed ${col};border-radius:${c.square ? 0 : 16}px;background:${c.mono ? 'rgba(255,255,255,0.85)' : 'rgba(2,6,23,0.55)'};">
    <div style="display:flex;flex-direction:column;align-items:center;gap:8px;max-width:420px;text-align:center;color:${c.mono ? '#000000' : '#FFFFFF'};">
      ${svg(no ? ICON.warn : ICON.down, 34, col, 2)}
      <span style="font-size:17px;font-weight:600;">${esc(no ? 'These can’t go' : `Drop to send ${n === 1 ? 'it' : n > 1 ? `these ${n}` : 'them'} to ${name}`)}</span>
      <span style="font-size:13px;line-height:1.5;opacity:.85;">${esc(no || 'Into its Downloads, one after another. The picture and the keys keep going meanwhile.')}</span>
    </div>
  </div>`;
}

function filesNews(m) {
  const C = S.conn;
  if (!C) return;
  if (m.type === 'drag') {
    C.drag = m.on ? { on: true, count: m.count, no: m.no || '' } : null;
  } else if (m.type === 'filesNo') {
    toast(NO_FILES[m.why] || 'Files can’t go to this Zirah', 4000);
  } else if (m.type === 'files') {
    // A new drop after the last one is over starts a new list
    if (!C.files || !C.files.order.some((n) => ['waiting', 'sending'].includes(C.files.items[n].state))) C.files = { items: {}, order: [] };
    clearTimeout(C.files.hide);
    for (const f of m.items || []) {
      C.files.items[f.n] = { ...f, sent: 0, state: 'waiting' };
      C.files.order.push(f.n);
    }
    const skipped = m.skipped || [];
    if (skipped.length) {
      const why = FILE_WHY[skipped[0].why] || 'Didn’t go';
      const low = why.charAt(0).toLowerCase() + why.slice(1);
      toast(skipped.length === 1 ? `“${skipped[0].name}” didn’t go: ${low}` : `${skipped.length} didn’t go (the first: ${low})`, 4500);
    }
    if (m.items && m.items.length) announce(`Sending ${m.items.length === 1 ? m.items[0].name : `${m.items.length} files`} to the Zirah`);
  } else if (m.type === 'fileSent') {
    const f = C.files && C.files.items[m.n];
    if (f && f.state !== 'done' && f.state !== 'failed') {
      f.state = 'sending';
      f.sent = m.sent;
    }
  } else if (m.type === 'fileDone') {
    const f = C.files && C.files.items[m.n];
    if (!f) return;
    f.state = m.ok ? 'done' : 'failed';
    f.why = !m.ok && offRaw().includes('files') ? 'ruled' : m.why;
    const F = C.files;
    const all = F.order.map((n) => F.items[n]);
    if (!all.some((x) => x.state === 'waiting' || x.state === 'sending')) {
      const done = all.filter((x) => x.state === 'done').length;
      announce(done === all.length ? `${done === 1 ? f.name + ' is' : done + ' files are'} on the Zirah` : `${all.length - done} of ${all.length} didn’t go`);
      // (all of them there: the card goes by itself after a while)
      if (done === all.length) F.hide = setTimeout(() => { if (S.conn === C && C.files === F) { C.files = null; renderLiveOver(); } }, 8000);
    }
  }
  if (S.page === 'Live') renderLiveOver();
}

function liveOverlay(k) {
  const { c } = k;
  const C = S.conn;
  const p = k.c.pop;
  const cardStyle = `display:flex;flex-direction:column;align-items:center;gap:10px;max-width:420px;padding:24px 28px;box-sizing:border-box;text-align:center;border-radius:${c.square ? 0 : 14}px;background:${c.mono ? '#FFFFFF' : c.dark ? 'rgba(11,24,46,0.92)' : 'rgba(255,255,255,0.95)'};border:${p.border};box-shadow:${p.shadow};color:${c.dark ? '#FFFFFF' : c.text};`;
  const wrap = (inner) => `<div style="position:absolute;inset:0;z-index:6;display:flex;align-items:center;justify-content:center;background:rgba(2,6,23,0.45);"><div role="alertdialog" style="${cardStyle}">${inner}</div></div>`;
  if (C.problem) {
    const codec = C.problem.startsWith('nocodec:') ? C.problem.slice(8) : '';
    return wrap(`${svg(ICON.warn, 30, c.mono ? '#000000' : c.warn.icon, 2)}
      <h2 style="font-size:18px;font-weight:600;">This computer can’t show the Zirah’s screen</h2>
      <p style="margin:0;line-height:1.55;color:${c.muted};font-size:13px;">${codec ? `Its web view has no decoder for the Zirah’s picture (${esc(codec)}, H.264).` : 'Its web view has no WebCodecs video decoder, which Zirah Remote shows the picture with.'} ${S.info.computer === 'Linux' ? 'On Linux that comes with WebKitGTK 2.44 or newer and GStreamer’s H.264 decoder (gstreamer1.0-libav).' : 'Update the system, then try again.'}</p>
      <span style="display:flex;gap:8px;margin-top:6px;">${button(k, 'Disconnect', 'disconnect', 'primary')}</span>`);
  }
  if (C.away && !C.ended) {
    // The line dropped: the app comes back by itself with the Zirah's
    // one-time key (the board "Coming back on its own")
    const until = new Date(C.away.until);
    const at = `${String(until.getHours()).padStart(2, '0')}:${String(until.getMinutes()).padStart(2, '0')}`;
    const title = C.away.title ? esc(C.away.title) : 'Coming back…';
    const detail = C.away.detail ? esc(C.away.detail) : `The line dropped. Your Zirah keeps everything as you left it, until ${at}. Nothing to type: this window tries again every few seconds.`;
    return wrap(`${spinner(30, c.mono ? '#000000' : c.dark ? 'rgba(255,255,255,0.85)' : c.accent)}
      <h2 style="font-size:18px;font-weight:600;">${title} <span id="awayclock" style="font-variant-numeric:tabular-nums;">${awayClock(C)}</span></h2>
      <p style="margin:0;line-height:1.55;color:${c.muted};font-size:13px;">${detail}</p>
      <span style="display:flex;gap:8px;margin-top:6px;">${button(k, 'Leave', 'disconnect', 'secondary')}${button(k, 'Try now', 'comeBackNow', 'primary')}</span>`);
  }
  if (C.ended) {
    return wrap(`${svg(C.ended.why === 'app' || C.ended.why === 'bye' ? ICON.power : ICON.stop, 30, c.mono ? '#000000' : c.muted, 2)}
      <h2 style="font-size:18px;font-weight:600;">${esc(C.ended.title)}</h2>
      ${C.ended.detail ? `<p style="margin:0;line-height:1.55;color:${c.muted};font-size:13px;">${esc(C.ended.detail)}</p>` : ''}
      <span style="display:flex;gap:8px;margin-top:6px;">${button(k, 'Your Zirahs', 'nav', 'secondary', { arg: 'Zirahs' })}${button(k, 'Connect again', 'connect', 'primary', { arg: C.zirah.id })}</span>`);
  }
  const e = C.engine && C.engine.info();
  if (!e || (!e.shown && !e.tilesDrawn)) {
    return `<div style="position:absolute;inset:0;z-index:4;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:12px;color:rgba(255,255,255,0.8);pointer-events:none;">${spinner(34, 'rgba(255,255,255,0.85)')}<span style="font-size:13px;">Waiting for the picture…</span></div>`;
  }
  return '';
}

// How long the line has been down, as m:ss
function awayClock(C) {
  const s = Math.max(0, Math.floor((Date.now() - C.away.since) / 1000));
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
}

// ---------------------------------------------------------------- render
function render() {
  const k = tokens(S.info.theme);
  const { c } = k;
  document.documentElement.style.setProperty('--focus', c.mono ? '#000000' : c.accent);
  if (S.page === 'Live') return renderLive(k);
  const focused = document.activeElement && document.activeElement.id;
  const pw = document.getElementById('password') || document.getElementById('code');
  const typed = pw ? pw.value : '';
  const typedIn = pw ? pw.id : '';
  const body = { Zirahs: pageZirahs, Find: pageFind, Connect: pageConnect }[S.page](k);
  document.getElementById('app').innerHTML = `
  <div class="win ${c.dark ? 'dark' : ''}" style="position:relative;width:100vw;height:100vh;display:flex;flex-direction:column;box-sizing:border-box;overflow:hidden;background:${c.wall};${c.wallPixel ? 'image-rendering:pixelated;' : ''}color:${c.text};font-family:${c.font};font-size:13px;">
    ${titleBar(k, 'Zirah Remote')}
    <div style="flex-grow:1;min-height:0;display:grid;grid-template-columns:244px minmax(0,1fr);gap:14px;padding:14px;box-sizing:border-box;image-rendering:auto;">
      ${rail(k)}
      <main style="display:flex;flex-direction:column;min-height:0;min-width:0;box-sizing:border-box;padding:22px 24px 0;border-radius:${c.r}px;background:${c.sheetBg};border:${c.sheetBorder};box-shadow:${c.sheetShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.text};">
        <div id="screen" style="display:flex;flex-direction:column;gap:16px;flex-grow:1;min-height:0;overflow:hidden;">${body}</div>
        ${footer(k)}
      </main>
    </div>
  </div>`;
  const pw2 = document.getElementById('password') || document.getElementById('code');
  if (pw2) {
    if (pw2.id === typedIn) pw2.value = typed;
    if (!pw2.disabled) pw2.focus();
  } else if (S.page === 'Find' && S.find.stage === 'numbers') {
    const i = Math.min(S.find.digits.length, 5);
    const el = document.getElementById('d' + i);
    if (el) el.focus();
  } else if (focused) {
    const el = document.getElementById(focused);
    if (el) {
      el.focus();
      if (el.setSelectionRange && el.type === 'text') el.setSelectionRange(el.value.length, el.value.length);
    }
  }
}

function footer(k) {
  const F = S.find;
  let f = null;
  if (S.page === 'Find') {
    f = {
      find: [[], []],
      numbers: [[button(k, 'Back', 'findBack', 'secondary', { icon: ICON.back })], [button(k, 'Pair', 'pairGo', 'primary', { disabled: F.digits.length !== 6, id: 'pair-btn' })]],
      checking: [[button(k, 'Stop', 'pairStop')], []],
      words: [[button(k, 'Stop', 'pairStop')], []],
      done: [[], []]
    }[F.stage];
  } else if (S.page === 'Connect') {
    f = { reaching: [[button(k, 'Stop', 'disconnect')], []], password: [[button(k, 'Cancel', 'disconnect')], []], checking: [[button(k, 'Cancel', 'disconnect')], []], waiting: [[button(k, 'Stop asking', 'disconnect')], []], failed: [[], []] }[S.conn.stage];
  }
  if (!f || (!f[0].length && !f[1].length)) return '<div style="height:18px;flex-shrink:0;"></div>';
  return `<div style="display:flex;align-items:center;gap:8px;flex-shrink:0;padding:14px 0 16px;border-top:1px solid ${k.c.line};">${f[0].join('')}<span style="flex-grow:1"></span>${f[1].join('')}</div>`;
}

// The live page: the stage (canvases, made once by live.js) stays; the bar,
// the panel and what lies over the picture are drawn again when they change
function renderLive(k) {
  const { c } = k;
  let win = document.getElementById('livewin');
  if (!win) {
    document.getElementById('app').innerHTML = `
    <div id="livewin" class="win dark" style="position:relative;width:100vw;height:100vh;display:flex;flex-direction:column;overflow:hidden;background:#05070B;color:#FFFFFF;font-family:${c.font};font-size:13px;">
      <div id="livetitle"></div>
      <div style="position:relative;flex:1;min-height:0;">
        <div id="stage" class="stage"></div>
        <div id="liveover"></div>
      </div>
    </div>`;
    win = document.getElementById('livewin');
  }
  win.style.fontFamily = c.font;
  const C = S.conn;
  document.getElementById('livetitle').innerHTML = S.full ? '' : titleBar(k, `${(C.info && C.info.name) || C.zirah.name} · Zirah Remote`);
  renderLiveOver(k);
}
function renderLiveOver(k = tokens(S.info.theme)) {
  const el = document.getElementById('liveover');
  if (!el) return;
  el.innerHTML = liveBar(k) + livePanel(k) + liveCorner(k) + liveDrop(k) + liveOverlay(k);
}

// ---------------------------------------------------------------- the flows
async function loadZirahs() {
  try {
    S.zirahs = await api.invoke('list_zirahs');
  } catch (e) {
    console.error(e);
  }
  S.loaded = true;
}

function nav(page) {
  if (page === S.page && page !== 'Find') return;
  if (S.page === 'Find' && page !== 'Find' && (S.find.stage === 'words' || S.find.stage === 'checking')) api.invoke('pair_cancel').catch(() => {});
  if (page === 'Find') {
    S.find = { ...S.find, stage: 'find', error: null, digits: '', words: null };
    S.page = 'Find';
    render();
    lookAround();
    return;
  }
  S.page = page;
  S.forgetAsk = null;
  if (page === 'Zirahs') loadZirahs().then(render);
  render();
}

async function lookAround() {
  if (S.find.looking) return;
  S.find.looking = true;
  render();
  try {
    S.find.found = await api.invoke('find_zirahs');
  } catch (e) {
    S.find.found = [];
  }
  S.find.looking = false;
  S.find.looked = true;
  if (S.page === 'Find') render();
}

function pickTarget(t) {
  S.find.target = t;
  S.find.stage = 'numbers';
  S.find.digits = '';
  S.find.error = null;
  render();
}

async function pairGo() {
  const F = S.find;
  if (F.digits.length !== 6 || !F.target) return;
  F.stage = 'checking';
  F.error = null;
  render();
  try {
    F.words = await api.invoke('pair_start', { address: F.target.address, code: F.digits });
  } catch (e) {
    F.error = failureOf(e);
    F.stage = F.error.code === 'numbers' ? 'numbers' : F.error.code === 'address' || F.error.code === 'no-answer' || F.error.code === 'not-paired' ? 'find' : 'numbers';
    if (F.error.code === 'numbers') F.digits = '';
    if (S.page === 'Find') render();
    return;
  }
  if (S.page !== 'Find' || F.stage !== 'checking') return;
  if (F.words.name) F.target = { ...F.target, name: F.words.name, look: F.words.look };
  F.stage = 'words';
  F.deadline = Date.now() + 30000;
  render();
  announce('Four words: ' + F.words.words.join(', '));
  try {
    F.paired = await api.invoke('pair_wait');
  } catch (e) {
    if (F.stage !== 'words') return;
    F.error = failureOf(e);
    F.stage = 'find';
    if (S.page === 'Find') render();
    return;
  }
  if (F.stage !== 'words') return;
  F.stage = 'done';
  await loadZirahs();
  if (S.page === 'Find') render();
  announce('Paired with ' + (F.paired.name || 'the Zirah'));
}

let conns = 0;
async function connect(id, address) {
  await stopLive();
  const z = S.zirahs.find((x) => x.id === id) || (S.find.paired && S.find.paired.id === id ? S.find.paired : null);
  if (!z) return;
  const me = ++conns;
  const ch = new api.Channel();
  S.conn = { id: me, zirah: z, stage: 'reaching', info: null, left: null, wrong: false, deadline: 0, error: null, ended: null, go: null, stats: null, hist: { rtt: [], kbps: [] }, panel: false, motion: false, problem: null, engine: null, channel: ch, barAway: false, clip: null };
  ch.onmessage = (buf) => { if (S.conn && S.conn.id === me) fromZirah(buf); };
  S.page = 'Connect';
  render();
  try {
    const info = await api.invoke('connect', { id, address: address || null, events: ch });
    if (!S.conn || S.conn.id !== me) return;
    S.conn.info = info;
    S.conn.stage = 'password';
  } catch (e) {
    if (!S.conn || S.conn.id !== me) return;
    S.conn.stage = 'failed';
    S.conn.error = failureOf(e);
  }
  render();
  loadZirahs();
}

async function signIn() {
  const C = S.conn;
  const pw = document.getElementById('password');
  if (!C || !pw || !pw.value || C.stage !== 'password') return;
  const password = pw.value;
  pw.value = '';
  C.stage = 'checking';
  C.wrong = false;
  render();
  try {
    await api.invoke('sign_in', { password });
  } catch (e) {
    C.stage = 'failed';
    C.error = failureOf(e);
    render();
  }
}

async function sendCode() {
  const C = S.conn;
  const el = document.getElementById('code');
  if (!C || !el || C.stage !== 'code') return;
  const code = el.value.replace(/\s+/g, '');
  if (!/^[0-9]{6}$/.test(code)) {
    C.codeWrong = false;
    announce('Type the six numbers your phone shows');
    el.focus();
    return;
  }
  el.value = '';
  C.stage = 'codeChecking';
  C.codeWrong = false;
  render();
  try {
    await api.invoke('send_code', { code });
  } catch (e) {
    C.stage = 'failed';
    C.error = failureOf(e);
    render();
  }
}

// What comes on the connection's channel (main.rs, to_page)
function fromZirah(buf) {
  const b = buf instanceof Uint8Array ? buf : new Uint8Array(buf);
  const C = S.conn;
  if (!C) return;
  if (b[0] === 1) return C.engine && C.engine.frame(b);
  if (b[0] === 2) return C.engine && C.engine.tiles(b);
  if (b[0] === 3) return C.sound && C.sound.packet(b.subarray(1));
  if (b[0] === 4) return C.engine && C.engine.pointer(b);
  if (b[0] !== 16) return;
  let m;
  try {
    m = JSON.parse(new TextDecoder().decode(b.subarray(1)));
  } catch (e) {
    return;
  }
  onEvent(m);
}

function onEvent(m) {
  const C = S.conn;
  switch (m.type) {
    case 'signIn':
      if (m.next === 'code') {
        // The second step: right password, or numbers wrong with tries left
        const again = !m.ok;
        C.stage = 'code';
        C.codeWrong = again;
        C.left = again ? m.left : null;
        render();
        announce(again ? 'Those aren’t the numbers' : 'The password is right. Now the six numbers from your phone');
        return;
      }
      if (m.ok) {
        if (C.stage === 'checking' || C.stage === 'codeChecking') render();
        return;
      }
      C.stage = 'password';
      C.wrong = true;
      C.left = m.left;
      render();
      announce('That isn’t the password');
      return;
    case 'waiting':
      C.stage = 'waiting';
      C.waitTotal = m.seconds || 30;
      C.deadline = Date.now() + C.waitTotal * 1000;
      render();
      return;
    case 'go': {
      const again = !!C.go || C.backRefused;
      // Back after a drop: a fresh picture, so a new engine on an empty stage
      if (C.engine) {
        C.engine.stop();
        C.engine = null;
        const stage = document.getElementById('stage');
        if (stage) stage.replaceChildren();
      }
      // (and the new connection's files from the Zirah, numbered anew)
      if (again) C.incoming = null;
      C.go = m;
      C.stage = 'live';
      C.away = null;
      C.backRefused = false;
      S.page = 'Live';
      render();
      startEngine(m);
      startSound();
      announce(again ? `Back on ${C.zirah.name}` : `Connected to ${C.zirah.name}${m.can === 'see' ? ', to see only' : ''}`);
      // (the Zirah's rules keep some parts off: said once, at the start)
      if (!again && m.can === 'use' && offNow().length) toast(`The Zirah’s rules keep ${offWords(offNow())} off`, 5000);
      return;
    }
    case 'comeBackKey':
      C.canComeBack = m.seconds;
      return;
    case 'ends':
      // The Zirah ends sessions after a time its owner set: when this one ends
      C.endsAt = m.at > 0 ? m.at : null;
      endsTicks(C);
      if (S.page === 'Live') renderLiveOver();
      return;
    case 'away':
      // (title and detail: the Zirah starting its security service again,
      // "service-away", is said calmly as Reconnecting…, words::away)
      C.away = { since: Date.now(), until: m.until, tries: 0, why: m.why || '', title: m.title || '', detail: m.detail || '' };
      if (C.engine) C.engine.end();
      // For work, the parts were that connection's (main.rs): its sound and
      // this computer's microphone stop, pages not printed went, and the
      // shortcuts are this computer's again; GO starts them anew
      stopSound(C);
      C.print = null;
      wantKeys();
      awayTicks(C);
      if (S.page === 'Live') renderLiveOver();
      announce(C.away.title || 'The line dropped. Coming back…');
      return;
    case 'trying':
      if (!C.away) return;
      C.away.tries = m.tries;
      C.away.until = m.until;
      return;
    case 'back':
      // GO follows, with the picture (the way may differ now: UDP or TCP 443)
      C.away = null;
      if (m.path && C.info) {
        C.info.path = m.path;
        C.info.relay = m.relay || '';
      }
      if (S.page === 'Live') renderLiveOver();
      return;
    case 'backRefused':
      // The Zirah no longer keeps it (its time ran out, or it restarted): the password, on this connection
      C.away = null;
      if (C.engine) {
        C.engine.stop();
        C.engine = null;
      }
      C.go = null;
      C.stats = null;
      C.stage = 'password';
      C.wrong = false;
      C.codeWrong = false;
      C.left = null;
      C.backRefused = true;
      S.page = 'Connect';
      render();
      announce('The Zirah no longer keeps your session. Sign in again.');
      return;
    case 'screen':
      if (C.go) {
        C.go.width = m.width;
        C.go.height = m.height;
      }
      if (C.engine) C.engine.screen(m);
      return;
    case 'screens': {
      // The Zirah's screens, and the one each window here shows (sizes and numbers only)
      const had = C.screens ? C.screens.length : 0;
      C.screens = Array.isArray(m.screens) ? m.screens.slice(0, 16).map((s) => ({ width: Number(s && s.width) | 0, height: Number(s && s.height) | 0 })) : [];
      C.shown = Array.isArray(m.shown) ? m.shown.slice(0, 4).map((s) => (Number.isInteger(s) && s >= 0 && s < C.screens.length ? s : -1)) : [];
      if (S.page === 'Live') renderLiveOver();
      if (had < 2 && C.screens.length > 1 && S.page === 'Live') toast(`The Zirah has ${C.screens.length} screens: switch at the top. Only the screen you see is sent`);
      return;
    }
    case 'full':
      // (its other windows closed, from one of them: out of full screen here too)
      if (!m.on && S.full) {
        S.full = false;
        api.win.setFullscreen(false).catch(() => {});
        render();
      }
      return;
    case 'stats': {
      C.stats = m.stats || {};
      const h = C.hist;
      h.rtt.push(C.stats.rttMs || 0);
      h.kbps.push(C.stats.sentKbps || 0);
      if (h.rtt.length > 60) h.rtt.shift();
      if (h.kbps.length > 60) h.kbps.shift();
      if (C.engine) C.engine.roundTrip(C.stats.rttMs || 0);
      if (S.page === 'Live') renderLiveOver();
      return;
    }
    case 'clipboard':
      toast(m.picture ? 'A picture copied on the Zirah: now on this computer’s clipboard too' : `Copied on the Zirah: now on this computer’s clipboard too`);
      return;
    case 'drag':
    case 'filesNo':
    case 'files':
    case 'fileSent':
    case 'fileDone':
      filesNews(m);
      return;
    case 'incoming':
    case 'incomingGot':
    case 'incomingDone':
    case 'printing':
      backNews(m);
      return;
    case 'layout': {
      const first = !C.layout;
      C.layout = m;
      if (C.engine) C.engine.keysChanged();
      if (first || m.ok !== false) toast(typingAs().replace('As this computer: ', 'The Zirah types as this computer: '));
      if (S.page === 'Live') renderLiveOver();
      return;
    }
    case 'letGo':
      letGo();
      return;
    case 'mic':
      micAnswer(m);
      return;
    case 'turnedOff':
      turnedOff(m);
      return;
    case 'ended':
      C.ended = m;
      C.away = null;
      if (C.engine) C.engine.end();
      stopSound(C);
      wantKeys();
      if (S.page === 'Live') renderLiveOver();
      else {
        C.stage = 'failed';
        C.error = { code: m.why, message: m.title, detail: m.detail };
        render();
      }
      announce(m.title);
      return;
  }
}

// While coming back: the clock on the card, each second (only its text, so a
// focused button stays focused)
// The Zirah's limit for a session (CONTRACT.md "Long days"): a chip in the
// live bar for the last 15 minutes, a note at 10, 5 and 1 minute
function endsLeft(C) {
  return C.endsAt ? Math.max(0, C.endsAt - Date.now()) : null;
}
function endsSoon(C) {
  const left = endsLeft(C);
  return left != null && left <= 15 * 60 * 1000;
}
function endsWords(C) {
  const min = Math.ceil(endsLeft(C) / 60000);
  return min <= 1 ? 'Ends in under a minute' : `Ends in ${min} min`;
}
function endsTicks(C) {
  clearInterval(C.endsTimer);
  if (!C.endsAt) return;
  const told = new Set();
  C.endsTimer = setInterval(() => {
    if (S.conn !== C || C.ended || !C.endsAt) return clearInterval(C.endsTimer);
    const min = Math.ceil(endsLeft(C) / 60000);
    for (const at of [10, 5, 1]) {
      if (min <= at && min > 0 && !told.has(at) && endsLeft(C) > (at - 1) * 60000) {
        told.add(at);
        const words = at === 1 ? 'The session ends in a minute (the Zirah’s limit)' : `The session ends in ${at} minutes (the Zirah’s limit)`;
        toast(words);
        announce(words);
      }
    }
    // (the chip comes at 15 minutes, and its minutes count down)
    const el = document.getElementById('endschip');
    if (S.page === 'Live' && (endsSoon(C) !== !!el || (el && el.textContent.trim() !== endsWords(C)))) renderLiveOver();
  }, 15000);
}

function awayTicks(C) {
  const t = setInterval(() => {
    if (S.conn !== C || !C.away || C.ended) return clearInterval(t);
    const el = document.getElementById('awayclock');
    if (el) el.textContent = awayClock(C);
  }, 1000);
}

// ---------------------------------------------------------------- for work
// What the Zirah does beside the picture (its HELLO's "desk", main.rs)
const desk = (what) => !!(S.conn && S.conn.go && Array.isArray(S.conn.go.desk) && S.conn.go.desk.includes(what));

// ---------------------------------------------------------------- sound (sound.js)
// The Zirah's sound plays here once in to see and use (its own speakers are
// quiet meanwhile); this computer's microphone only when the person turns it
// on, each time, and the Zirah says it's on

function startSound() {
  const C = S.conn;
  if (!C || C.sound || !desk('sound')) return;
  C.sound = window.ZirahSound.player();
  if (C.sound && S.soundMuted) C.sound.muted = true;
  C.mic = 'off';
}

function stopSound(C) {
  if (!C) return;
  clearTimeout(C.micTimer);
  if (C.micHere) C.micHere.stop();
  C.micHere = null;
  if (C.mic && C.mic !== 'off') api.invoke('ask_mic', { on: false, zirah: false }).catch(() => {});
  C.mic = 'off';
  if (C.sound) C.sound.stop();
  C.sound = null;
}

function soundNow() {
  const C = S.conn;
  const g = (C && C.go) || {};
  if (g.can !== 'use') return 'It plays on the Zirah (see only)';
  if (!C.sound) return desk('sound') ? 'This computer can’t play it' : window.ZirahSound.can.sound ? 'This Zirah doesn’t send it' : 'This computer can’t play it';
  if (C.sound.muted) return 'Muted here (quiet on the Zirah too)';
  const i = C.sound.info();
  if (!i.playing) return 'Waiting for a click in the window';
  return `Plays here, ${i.held || 60} ms behind${i.lost ? ` · ${num(i.lost)} lost` : ''}`;
}

// The microphone off: here, and on the Zirah (unless it's the Zirah that said so)
function micOff(tellZirah) {
  const C = S.conn;
  if (!C) return;
  clearTimeout(C.micTimer);
  if (C.micHere) C.micHere.stop();
  C.micHere = null;
  C.mic = 'off';
  api.invoke('ask_mic', { on: false, zirah: tellZirah }).catch(() => {});
  if (S.page === 'Live') renderLiveOver();
}

function micAnswer(m) {
  const C = S.conn;
  if (!C) return;
  clearTimeout(C.micTimer);
  if (m.on) {
    // (on while not wanted here any more: off again)
    if (C.mic !== 'opening' || !C.micHere) return micOff(true);
    C.mic = 'on';
    toast('The Zirah hears this computer’s microphone now');
    announce('Microphone on');
  } else {
    const was = C.mic;
    micOff(false);
    if (was && was !== 'off') {
      toast({
        here: 'The microphone was turned off at the Zirah',
        locked: 'The Zirah is locked. Unlock it, then turn the microphone on.',
        error: 'The Zirah couldn’t give this computer’s microphone to its programs',
        see: 'The microphone is only for see and use'
      }[m.why] || 'The microphone is off', 4000);
      announce('Microphone off');
    }
  }
  if (S.page === 'Live') renderLiveOver();
}
const letGoKeys = () => (mac() ? '⌃⌥⇧L' : 'Ctrl+Alt+Shift+L');

// The Zirah's rules for work (CONTRACT.md "Rules"): parts it doesn't offer,
// or turned off while connected. Those stop here at once (main.rs), the
// bar's buttons for them go, and the page says which. Files and copying go
// each way on their own: files (to the Zirah) and send (from it), copy-to and
// copy-from (clipboard: both)
const OFF_WORDS = {
  clipboard: 'copying', 'copy-from': 'copying from the Zirah', 'copy-to': 'copying to the Zirah',
  files: 'files to the Zirah', send: 'files from the Zirah', 'files-both': 'files both ways',
  print: 'printing here', sound: 'sound', mic: 'the microphone'
};
function offRaw() {
  const C = S.conn;
  return C && C.go && Array.isArray(C.go.off) ? C.go.off : [];
}
// (both ways of one part: said once)
function offSaid(all) {
  const has = (n) => all.includes(n);
  const out = [];
  if (has('clipboard') || (has('copy-from') && has('copy-to'))) out.push('clipboard');
  else ['copy-from', 'copy-to'].forEach((n) => { if (has(n)) out.push(n); });
  if (has('files') && has('send')) out.push('files-both');
  else ['files', 'send'].forEach((n) => { if (has(n)) out.push(n); });
  ['print', 'sound', 'mic'].forEach((n) => { if (has(n)) out.push(n); });
  return out;
}
function offNow() {
  return offSaid(offRaw());
}
function offWords(list) {
  const w = list.map((n) => OFF_WORDS[n] || n);
  return w.length < 2 ? (w[0] || '') : `${w.slice(0, -1).join(', ')} and ${w[w.length - 1]}`;
}
function turnedOff(m) {
  const C = S.conn;
  if (!C || !C.go) return;
  C.go.desk = Array.isArray(m.desk) ? m.desk : [];
  C.go.off = Array.isArray(m.all) ? m.all : [];
  const newly = (Array.isArray(m.off) ? m.off : []).filter((n) => OFF_WORDS[n]);
  // (no sound from the Zirah, or no microphone to it, from now)
  if (newly.includes('sound')) stopSound(C);
  else if (newly.includes('mic') && C.mic && C.mic !== 'off') micOff(true);
  // What was going stops at once (main.rs, back.rs, the line): said on its card
  let stopped = !!(newly.includes('print') && C.print);
  if (newly.includes('print')) C.print = null;
  const stop = (list, kinds, going) => {
    if (!list) return;
    list.order.forEach((n) => {
      const f = list.items[n];
      if (kinds.some((w) => newly.includes(w)) && going.includes(f.state)) {
        f.state = 'failed';
        f.why = 'ruled';
        stopped = true;
      }
    });
  };
  stop(C.files, ['files'], ['waiting', 'sending']);
  stop(C.incoming, ['send'], ['coming']);
  if (S.page === 'Live') renderLiveOver();
  if (!newly.length) return;
  const said = offWords(offSaid(newly));
  toast(stopped ? 'Stopped: this was turned off on the Zirah.' : `Turned off on the Zirah from now on: ${said}`, 6000);
  announce(`${stopped ? 'Stopped. ' : ''}Turned off on the Zirah from now on: ${said}`);
}

function typingAs() {
  const C = S.conn;
  if (!desk('layout')) return 'With the Zirah’s own layout';
  const l = C.layout;
  if (!l) return 'With the Zirah’s own layout (this computer’s has no match there)';
  const name = l.name || (l.variant ? `${l.layout} (${l.variant})` : l.layout);
  return l.ok ? `As this computer: ${name}` : `With the Zirah’s own layout (it has no ${name})`;
}

function shortcutsNow() {
  const C = S.conn;
  if (!C) return '';
  if (C.letGo) return `This computer’s (click the picture to give them to the Zirah)`;
  if (C.keysKind === 'permission') return 'This computer’s: Zirah Remote needs Accessibility in System Settings › Privacy & Security';
  if (C.keysKind === 'none') return 'This computer’s (it doesn’t let them go)';
  return `The Zirah’s; ${letGoKeys()} lets go`;
}

// This computer's shortcuts go to the Zirah while its picture fills the
// screen and this window has the keys, until ⌃⌥⇧L (keycap.rs)
async function wantKeys() {
  const C = S.conn;
  if (!C) return;
  const on = !!(C.go && C.go.can === 'use' && C.stage === 'live' && !C.ended && !C.away && S.full && !C.letGo && document.hasFocus());
  if (on === !!C.capturing) return;
  C.capturing = on;
  let kind = 'none';
  try { kind = await api.invoke('capture_keys', { on, ask: on }); } catch (e) { /* stays here */ }
  if (S.conn !== C) return;
  C.keysKind = kind;
  if (on) {
    // Said once, the first time
    let seen = false;
    try { seen = localStorage.getItem('zirah-remote.keys-hint') === '1'; } catch (e) { /* no storage */ }
    if (kind === 'permission') toast('To send ⌘Tab and ⌘Space to the Zirah, turn on Zirah Remote in System Settings › Privacy & Security › Accessibility', 7000);
    else if (!seen && kind !== 'none') {
      toast(`Your shortcuts go to the Zirah now. ${letGoKeys()} lets go.`, 6000);
      try { localStorage.setItem('zirah-remote.keys-hint', '1'); } catch (e) { /* no storage */ }
    }
  }
  if (S.page === 'Live') renderLiveOver();
}

function startEngine(go) {
  const C = S.conn;
  const stage = document.getElementById('stage');
  if (!stage || C.engine) return;
  C.engine = ZirahLive.create({
    stage,
    mac: mac(),
    send: (events) => api.invoke('input', { events }),
    keyTable: () => api.invoke('key_table'),
    beforePaste: () => clipboardOver(),
    power: () => ACT.power(),
    letGo: () => letGo(),
    pressed: () => {
      if (C.letGo) {
        C.letGo = false;
        wantKeys();
      }
    },
    onProblem: (p) => {
      C.problem = p;
      renderLiveOver();
    }
  });
  C.engine.go(go).then(() => { renderLiveOver(); wantKeys(); });
  // the "Waiting for the picture" note goes when the first frame shows
  const watch = setInterval(() => {
    if (!S.conn || S.conn !== C || !C.engine) return clearInterval(watch);
    if (C.engine.info().shown || C.engine.info().tilesDrawn) {
      clearInterval(watch);
      renderLiveOver();
    }
  }, 150);
  clipboardOver();
}

async function clipboardOver() {
  const C = S.conn;
  if (!C || !C.go || C.go.can !== 'use') return;
  try {
    const sent = await api.invoke('clipboard_to_zirah', { last: C.clip });
    if (sent != null) C.clip = sent;
  } catch (e) { /* stays local */ }
}

function toast(text, ms = 2600) {
  const C = S.conn;
  if (!C) return;
  C.toast = text;
  if (S.page === 'Live') renderLiveOver();
  clearTimeout(C.toastTimer);
  C.toastTimer = setTimeout(() => {
    C.toast = null;
    if (S.page === 'Live') renderLiveOver();
  }, ms);
}

// ⌃⌥⇧L, from the page or from keycap.rs: this computer's shortcuts are its own again
function letGo() {
  const C = S.conn;
  if (!C || C.letGo) return;
  C.letGo = true;
  if (C.engine) C.engine.releaseAll();
  wantKeys();
  toast('Your shortcuts are this computer’s again. Click the picture to give them back.', 4000);
  announce('Your shortcuts are this computer’s again');
}

async function stopLive() {
  const C = S.conn;
  if (!C) return;
  if (C.engine) C.engine.stop();
  stopSound(C);
  C.engine = null;
  if (C.capturing) api.invoke('capture_keys', { on: false, ask: false }).catch(() => {});
  S.conn = null;
  try {
    await api.invoke('disconnect');
  } catch (e) { /* gone */ }
  if (S.full) {
    S.full = false;
    try { await api.win.setFullscreen(false); } catch (e) { /* fine */ }
  }
}

// Full screen on a computer with more screens: a window on each of the
// others, each with one of the Zirah's screens (src-tauri full_screens)
async function fullScreens(on) {
  const C = S.conn;
  if (!C || !C.go || !C.go.screens || !C.screens || C.screens.length < 2) return;
  try {
    const shown = await api.invoke('full_screens', { on });
    if (on && Array.isArray(shown) && shown.length > 1) toast(`${shown.length} of the Zirah’s screens, one on each of yours`);
  } catch (e) { /* one window, as before */ }
}

// ---------------------------------------------------------------- actions
const ACT = {
  filesStop: () => api.invoke('files_stop').catch(() => {}),
  filesClose: () => {
    if (S.conn) S.conn.files = null;
    renderLiveOver();
  },
  incomingStop: (n) => api.invoke('incoming_stop', { n: Number(n) }).catch(() => {}),
  incomingShow: (n) => api.invoke('incoming_show', { n: Number(n) }).catch(() => toast('It isn’t there any more', 3000)),
  incomingClose: () => {
    if (S.conn) S.conn.incoming = null;
    renderLiveOver();
  },
  incomingAccept: (n) => {
    const f = S.conn && S.conn.incoming && S.conn.incoming.items[n];
    if (f) f.ask = false;
    api.invoke('incoming_accept', { n: Number(n) }).catch(() => {});
    renderLiveOver();
  },
  incomingDecline: (n) => {
    const f = S.conn && S.conn.incoming && S.conn.incoming.items[n];
    if (f) f.declined = true;
    api.invoke('incoming_stop', { n: Number(n) }).catch(() => {});
  },
  printNow: async (n) => {
    const C = S.conn;
    if (!C || !C.print || C.print.opening) return;
    const P = C.print;
    P.opening = true;
    renderLiveOver();
    const name = (C.info && C.info.name) || C.zirah.name;
    try {
      await api.invoke('print_now', { n: Number(n) });
      if (C.print === P) C.print = null;
      if (!mac()) toast(`Pages from ${name} are open in this computer’s PDF app: print them from there`, 4500);
    } catch (e) {
      const why = typeof e === 'string' ? e : 'error';
      if (why !== 'busy' && C.print === P) C.print = null;
      toast(PRINT_NOW_WHY[why] || PRINT_NOW_WHY.error, 5000);
    }
    P.opening = false;
    if (S.conn === C && S.page === 'Live') renderLiveOver();
  },
  fromZirah: async (arg) => {
    const [choice, id] = String(arg).split('|');
    let dismissed = null;
    try {
      dismissed = await api.invoke('set_from_zirah', { id, choice });
    } catch (e) {
      toast(typeof e === 'string' ? e : 'It couldn’t be kept', 4000);
      return;
    }
    S.zirahs.forEach((z) => { if (z.id === id) z.fromZirah = choice; });
    const C = S.conn;
    if (C && C.zirah && C.zirah.id === id) {
      C.zirah.fromZirah = choice;
      // (at once: Never drops the pages waiting and stops the file coming; Always takes the one waiting)
      if (dismissed != null && C.print && C.print.n === dismissed) C.print = null;
      if (choice === 'always' && C.incoming) C.incoming.order.forEach((n) => { const f = C.incoming.items[n]; if (f.state === 'coming') f.ask = false; });
    }
    announce(`Files and pages from this Zirah: ${choice === 'always' ? 'Always' : choice === 'never' ? 'Never' : 'Ask'}. ${TAKES_SAID[choice] || ''}`);
    if (S.page === 'Live') renderLiveOver();
    else render();
  },
  printDismiss: (n) => {
    const C = S.conn;
    if (C && C.print && C.print.n === Number(n)) C.print = null;
    api.invoke('print_dismiss', { n: Number(n) }).catch(() => {});
    renderLiveOver();
  },
  update: async () => {
    const U = S.update;
    if (!U.offer || U.stage === 'working' || U.stage === 'done') return;
    U.stage = 'working';
    U.error = null;
    render();
    announce(`Downloading Zirah Remote ${U.offer.version}`);
    try {
      U.done = await api.invoke('update_install');
      U.stage = 'done';
    } catch (e) {
      U.error = failureOf(e);
      U.stage = 'failed';
    }
    render();
  },
  nav: (page) => {
    if (S.conn && (page === 'Zirahs' || page === 'Find')) stopLive().then(() => nav(page));
    else nav(page);
  },
  look: (name) => {
    if (!THEMES[name]) return;
    S.info.theme = name;
    render();
    api.invoke('set_theme', { theme: name }).catch(() => {});
    announce('Look: ' + name);
  },
  look4: () => lookAround(),
  pick: (id) => {
    const f = S.find.found.find((x) => x.id === id);
    if (f) pickTarget({ name: f.name, address: f.address, id: f.id, look: f.look });
  },
  connectFound: (savedId) => {
    const f = S.find.found.find((x) => x.id === savedId);
    connect(f ? f.saved : savedId, f ? f.address : null);
  },
  typed: () => {
    const a = S.find.address.trim();
    if (a) pickTarget({ name: a, address: a });
  },
  findBack: () => {
    S.find.stage = 'find';
    S.find.error = null;
    render();
  },
  pairGo,
  pairStop: () => {
    api.invoke('pair_cancel').catch(() => {});
    S.find.stage = 'find';
    S.find.error = null;
    render();
  },
  connect: (id) => connect(id),
  signIn,
  sendCode,
  forgetAsk: (id) => {
    S.forgetAsk = id;
    render();
  },
  forgetNo: () => {
    S.forgetAsk = null;
    render();
  },
  forgetYes: async (id) => {
    try {
      await api.invoke('forget', { id });
    } catch (e) {
      S.notice = { kind: 'danger', ...failureOf(e) };
    }
    S.forgetAsk = null;
    await loadZirahs();
    render();
  },
  comeBackNow: () => api.invoke('come_back_now').catch(() => {}),
  disconnect: async () => {
    const back = S.conn && S.conn.zirah;
    await stopLive();
    S.page = 'Zirahs';
    await loadZirahs();
    render();
    if (back) announce('Disconnected from ' + back.name);
  },
  panel: () => {
    S.conn.panel = !S.conn.panel;
    renderLiveOver();
  },
  mode: (m) => {
    const motion = m === 'motion';
    if (S.conn.motion === motion) return;
    S.conn.motion = motion;
    api.invoke('input', { events: [{ t: 'mode', motion }] }).catch(() => {});
    renderLiveOver();
  },
  full: async () => {
    S.full = !S.full;
    try { await api.win.setFullscreen(S.full); } catch (e) { S.full = false; }
    render();
    await fullScreens(S.full);
    if (S.conn && S.conn.engine) S.conn.engine.focus();
    wantKeys();
  },
  // The Zirah's sound, muted or played here
  sound: () => {
    const C = S.conn;
    if (!C || !C.sound) return;
    C.sound.muted = S.soundMuted = !C.sound.muted;
    renderLiveOver();
  },
  // This computer's microphone on the Zirah: opened here first (the system
  // may ask), then asked of the Zirah, which says when it's on
  mic: async () => {
    const C = S.conn;
    if (!C || !C.go || C.go.can !== 'use' || C.ended || !desk('mic')) return;
    if (C.mic === 'on' || C.mic === 'opening') return micOff(true);
    C.mic = 'opening';
    renderLiveOver();
    let here = null;
    try {
      await api.invoke('ask_mic', { on: true, zirah: false });
      here = await window.ZirahSound.microphone((b) => {
        if (S.conn === C && C.mic === 'on') api.invoke('mic_packet', b).catch(() => {});
      });
    } catch (e) {
      if (S.conn !== C || C.mic !== 'opening') return;
      micOff(false);
      toast(e && e.name === 'NotAllowedError'
        ? 'This computer didn’t let Zirah Remote use its microphone. Allow it in the system’s settings, then try again.'
        : 'This computer’s microphone couldn’t be opened', 5000);
      return;
    }
    if (S.conn !== C || C.mic !== 'opening') return here.stop();   // turned off meanwhile
    C.micHere = here;
    api.invoke('ask_mic', { on: true, zirah: true }).catch(() => {});
    C.micTimer = setTimeout(() => {
      if (S.conn !== C || C.mic !== 'opening') return;
      micOff(true);
      toast('The Zirah didn’t answer about the microphone');
    }, 6000);
  },
  // The Zirah's lock and power menu (as Ctrl+Alt+Del would open it)
  power: () => {
    if (!S.conn || !S.conn.go || S.conn.go.can !== 'use' || S.conn.ended || !desk('power')) return;
    api.invoke('input', { events: [{ t: 'power' }] }).catch(() => {});
    toast('The Zirah’s lock and power menu is open there');
  },
  // The window's switch: the screen before or after, of those not on another window
  screen: (dir) => {
    const C = S.conn;
    const free = freeScreens();
    if (!C || free.length < 2) return;
    const at = C.shown && C.shown[0] >= 0 ? C.shown[0] : 0;
    const i = free.indexOf(at);
    const to = free[((i < 0 ? 0 : i) + (Number(dir) < 0 ? -1 : 1) + free.length) % free.length];
    const feeds = [to, ...(C.shown || []).slice(1).filter((s) => s >= 0)];
    C.shown = [to, ...(C.shown || []).slice(1)];
    api.invoke('input', { events: [{ t: 'show', feeds }] }).catch(() => {});
    renderLiveOver();
    toast(`Screen ${to + 1} of ${C.screens.length} · only the screen you see is sent`);
    if (C.engine) C.engine.focus();
  },
  close: async () => {
    if (S.conn) await stopLive();
    api.win.close();
  },
  minimize: () => api.win.minimize(),
  zoom: () => {
    S.max = !S.max;
    api.win.toggleMaximize();
  }
};

document.addEventListener('click', (e) => {
  const el = e.target.closest('[data-act]');
  if (!el || el.disabled || el.tagName === 'INPUT') return;
  const fn = ACT[el.dataset.act];
  if (fn) fn(el.dataset.arg);
});
document.addEventListener('submit', (e) => {
  e.preventDefault();
  if (e.target.id === 'signin') signIn();
  if (e.target.id === 'code-form') sendCode();
});
document.addEventListener('input', (e) => {
  const t = e.target;
  if (t.id === 'addr') {
    S.find.address = t.value;
    const b = document.getElementById('addr-next');
    if (b) {
      b.disabled = !t.value.trim();
      b.style.opacity = b.disabled ? 0.45 : 1;
    }
  } else if (t.classList && t.classList.contains('digit')) {
    // Typing (or pasting) numbers fills the boxes from the one typed in
    const i = Number(t.dataset.i);
    const typed = t.value.replace(/\D/g, '');
    const d = S.find.digits.padEnd(6, ' ').split('');
    for (let n = 0; n < typed.length && i + n < 6; n++) d[i + n] = typed[n];
    if (!typed) d[i] = ' ';
    S.find.digits = d.join('').replace(/\s+$/, '').replace(/ /g, '');
    S.find.error = null;
    render();
    if (S.find.digits.length === 6) {
      const b = document.getElementById('pair-btn');
      if (b) b.focus();
    }
  }
});
document.addEventListener('keydown', (e) => {
  const t = e.target;
  if (t.id === 'addr' && e.key === 'Enter') ACT.typed();
  if (t.classList && t.classList.contains('digit')) {
    const i = Number(t.dataset.i);
    if (e.key === 'Backspace' && !t.value && i > 0) {
      e.preventDefault();
      S.find.digits = S.find.digits.slice(0, i - 1);
      render();
    } else if (e.key === 'Enter' && S.find.digits.length === 6) pairGo();
  }
});
document.addEventListener('paste', (e) => {
  const t = e.target;
  if (!(t.classList && t.classList.contains('digit'))) return;
  const text = (e.clipboardData && e.clipboardData.getData('text')) || '';
  const digits = text.replace(/\D/g, '').slice(0, 6);
  if (!digits) return;
  e.preventDefault();
  S.find.digits = digits;
  render();
});

// The countdowns' numbers, once a second
setInterval(() => {
  for (const el of document.querySelectorAll('[data-deadline]')) {
    el.textContent = Math.max(0, Math.ceil((Number(el.dataset.deadline) - Date.now()) / 1000));
  }
}, 250);

// The live bar steps aside when the pointer is away from the top for a while
let barTimer = 0;
document.addEventListener('pointermove', (e) => {
  const C = S.conn;
  if (S.page !== 'Live' || !C) return;
  const near = e.clientY < 90;
  if (near && C.barAway) {
    C.barAway = false;
    renderLiveOver();
  }
  clearTimeout(barTimer);
  barTimer = setTimeout(() => {
    if (S.conn === C && !C.panel && !C.barAway && S.page === 'Live') {
      C.barAway = true;
      const bar = document.getElementById('livebar');
      if (bar) bar.classList.add('away');
    }
  }, near ? 6000 : 2500);
});

// Back to the window: this computer's clipboard to the Zirah, if it changed;
// the shortcuts go to the Zirah only while this window has the keys
window.addEventListener('focus', () => {
  if (S.page === 'Live') clipboardOver();
  // (the app lets go by itself when the window loses the keys: asked again)
  if (S.conn) S.conn.capturing = null;
  wantKeys();
});
window.addEventListener('blur', () => wantKeys());

// ---------------------------------------------------------------- another window
// Full screen on a computer with more screens: this window shows one of the
// Zirah's screens on one of this computer's others (src-tauri full_screens;
// its label is feed-1…feed-3). Only the picture, its pointer and keys, and
// a small bar to leave full screen.
async function feedWindow(feed) {
  const k = tokens(S.info.theme);
  const { c } = k;
  document.getElementById('app').innerHTML = `
    <div id="livewin" class="win dark" style="position:relative;width:100vw;height:100vh;overflow:hidden;background:#05070B;color:#FFFFFF;font-family:${c.font};font-size:13px;">
      <div id="stage" class="stage"></div>
      <div id="feedbar" class="livebar away" role="toolbar" aria-label="This window" style="position:absolute;top:10px;left:50%;transform:translateX(-50%);z-index:5;display:flex;align-items:center;gap:8px;padding:5px 6px 5px 12px;border-radius:${c.square ? 0 : 12}px;background:rgba(11,24,46,0.78);color:#FFFFFF;white-space:nowrap;">
        <span id="feedname" style="font-size:12px;font-weight:600;">Screen</span>
        <button type="button" id="feedleave" class="btn" aria-label="Leave full screen" title="Leave full screen" style="height:28px;padding:0 10px;display:inline-flex;align-items:center;gap:6px;border:none;border-radius:${c.square ? 0 : 7}px;background:transparent;color:#FFFFFF;font-size:12px;font-weight:600;">${svg(ICON.unfull, 15, 'currentColor', 2.1)}Leave full screen</button>
      </div>
    </div>`;
  document.getElementById('feedleave').addEventListener('click', () => api.invoke('full_screens', { on: false }).catch(() => {}));
  let away = 0;
  document.addEventListener('pointermove', (e) => {
    const bar = document.getElementById('feedbar');
    if (!bar) return;
    if (e.clientY < 90) bar.classList.remove('away');
    clearTimeout(away);
    away = setTimeout(() => bar.classList.add('away'), e.clientY < 90 ? 6000 : 2500);
  });
  let engine = null;
  // (what comes before the engine is ready waits, in order: the pointer and
  // pictures main.rs kept for this window first, then what came meanwhile;
  // taken as it came, a kept pointer would undo a newer one)
  let ready = false;
  const early = [];
  const channel = new api.Channel();
  const take = (b) => {
    if (b[0] === 1) return engine.frame(b);
    if (b[0] === 2) return engine.tiles(b);
    if (b[0] === 4) return engine.pointer(b);
    if (b[0] !== 16) return;
    let m;
    try {
      m = JSON.parse(new TextDecoder().decode(b.subarray(1)));
    } catch (e) {
      return;
    }
    if (m.type === 'screen') engine.screen(m);
  };
  channel.onmessage = (buf) => {
    const b = buf instanceof Uint8Array ? buf : new Uint8Array(buf);
    if (!ready) {
      if (early.length < 240) early.push(b);
      return;
    }
    take(b);
  };
  let r;
  try {
    r = await api.invoke('feed_channel', { events: channel });
  } catch (e) {
    api.win.close();
    return;
  }
  if (r.screen != null) document.getElementById('feedname').textContent = `Screen ${r.screen + 1}`;
  engine = ZirahLive.create({ stage: document.getElementById('stage'), mac: mac(), feed, send: (events) => api.invoke('input', { events }),
                             keyTable: () => api.invoke('key_table') });
  // (its size comes with its first picture's SCREEN)
  await engine.go({ ...r.go, width: 0, height: 0 });
  for (const b of early.splice(0)) take(b);
  ready = true;
}

// ---------------------------------------------------------------- start
(async function start() {
  try {
    S.info = { ...S.info, ...(await api.invoke('app_info')) };
  } catch (e) {
    console.error(e);
  }
  // One of the windows on this computer's other screens
  const feed = api.real && api.win && /^feed-[1-3]$/.test(api.win.label) ? Number(api.win.label.slice(5)) : 0;
  if (feed) {
    if (!THEMES[S.info.theme]) S.info.theme = 'Frosted';
    return feedWindow(feed);
  }
  // ZIRAH_REMOTE_MOCK in the app: its window, the stand-in's answers
  if (api.real && S.info.mock != null) {
    const mock = window.ZirahMock.api(S.info.mock);
    mock.win = api.win;
    api = mock;
    S.info = { ...S.info, ...(await api.invoke('app_info')) };
  }
  if (!THEMES[S.info.theme]) S.info.theme = 'Frosted';
  // What this webview can do with sound, before any connection says so in its HELLO
  try {
    const can = await Promise.race([window.ZirahSound.ready, new Promise((r) => setTimeout(() => r({ sound: false, mic: false }), 2000))]);
    await api.invoke('webview_can', { sound: !!can.sound, mic: !!can.mic });
  } catch (e) { /* the stand-in */ }
  await loadZirahs();
  render();
  checkUpdate(false);
  if (api.demo) api.demo({ S, ACT, render, nav, connect, pickTarget, pairGo, lookAround });
})();
