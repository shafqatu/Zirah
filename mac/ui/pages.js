// Zirah for Mac's own pages, drawn with USB Maker's look kit (kit.js):
//   index.html?page=setup     the first open: Download, From your Mac, Set up
//   index.html?page=settings  Settings… (This Mac's share, Shared folders, …)
//   index.html?page=card      over Zirah's screen: paused, saving, off, stopped
// The app (mac/Zirah) sends its state with window.fromMac(state); a click
// sends zirah.post({act, …}) back. Designed on the canvas (MacSetup,
// MacSettings, MacWindow boards).
'use strict';
const PAGE = new URLSearchParams(location.search).get('page') || 'setup';
let S = { theme: 'Frosted', step: 'welcome', page: 'share', mac: {}, settings: {} };
let slide = 0;

const post = (m) => window.zirah && window.zirah.post(m);

// The look these pages wear: Zirah's own; when Zirah is dark (it follows
// the Mac), the kit's dark look, Glass, since the kit's other looks are light
// only. k.chosen is Zirah's look either way (the look picker shows it).
function look() {
  const k = tokens(S.dark && S.theme !== 'Glass' ? 'Glass' : S.theme);
  k.chosen = S.theme;
  return k;
}
window.fromMac = (state) => { S = Object.assign({}, S, state); render(); };

// ------------------------------------------------------------ extra icons
Object.assign(ICON, {
  laptop: 'M5 6a1 1 0 0 1 1-1h12a1 1 0 0 1 1 1v9H5z M3 18h18 M3 18l1.5-3h15L21 18',
  globe: 'M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3.5 9h17 M3.5 15h17 M12 3c-2.5 3-2.5 15 0 18 M12 3c2.5 3 2.5 15 0 18',
  keyboard: 'M3 7h18v10H3z M6.5 10h1 M9.5 10h1 M12.5 10h1 M15.5 10h1 M7 14h10',
  clock: 'M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2',
  moon: 'M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z',
  memory: 'M4 7h16v10H4z M7 7v10 M10 7v10 M13 7v10 M16 7v10 M4 20v-3 M20 20v-3',
  chip: 'M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4',
  copy: 'M9 9h10v11H9z M5 15V4h10',
  pause: 'M8 5v14 M16 5v14',
  play: 'M7 4l12 8l-12 8z',
  full: 'M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5',
  trash: 'M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13',
  refresh: 'M20 11a8 8 0 1 0-2.3 5.7 M20 5v6h-6',
  plus: 'M12 5v14 M5 12h14',
  info: 'M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5v.5',
  drag: 'M9 4h10v12H9z M5 8v12h10 M3 3l3 3',
  mic: 'M12 3a3 3 0 0 1 3 3v6a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M5 11a7 7 0 0 0 14 0 M12 18v3'
});

const gb = (bytes) => (bytes >= 10e9 ? Math.round(bytes / 1e9) : (bytes / 1e9).toFixed(1)) + ' GB';
const gib = (bytes) => Math.round(bytes / 2 ** 30);

// ------------------------------------------------------------ small pieces
function toggle(k, on, label, key) {
  const { c } = k;
  if (c.classic || c.mono) {
    return `<button type="button" role="switch" aria-checked="${on}" aria-label="${esc(label)}" data-act="toggle" data-arg="${key}" style="width:18px;height:18px;padding:0;flex-shrink:0;border:1px solid #000000;background:#FFFFFF;box-shadow:${k.name === 'Unix Classic' ? 'inset 1px 1px 0 #5E6373' : 'none'};display:flex;align-items:center;justify-content:center;color:#000000;">${on ? svg(ICON.check, 13, 'currentColor', 3.4) : ''}</button>`;
  }
  const bg = on ? (k.name === 'Gel' ? 'linear-gradient(180deg, #A8CCFF 0%, #4C8DF0 48%, #2A6BD8 52%, #5FA0F5 100%)' : c.accent) : c.dark ? 'rgba(255,255,255,0.2)' : 'rgba(15,23,42,0.16)';
  return `<button type="button" role="switch" aria-checked="${on}" aria-label="${esc(label)}" data-act="toggle" data-arg="${key}" style="position:relative;width:38px;height:22px;padding:0;flex-shrink:0;border:none;border-radius:11px;background:${bg};box-shadow:${k.name === 'Gel' ? 'inset 0 1px 2px rgba(0,0,0,0.25)' : 'none'};">
    <span style="position:absolute;top:2px;left:${on ? 18 : 2}px;width:18px;height:18px;border-radius:50%;background:#FFFFFF;box-shadow:0 1px 3px rgba(15,23,42,0.3);transition:left 0.12s ease;"></span></button>`;
}

function row(k, icon, head, sub, right, last, tight) {
  const { c } = k;
  return `<div style="display:flex;align-items:center;gap:12px;padding:${tight ? 6 : 9}px 14px;${last ? '' : `border-bottom:1px solid ${c.line};`}">
    ${icon ? tile(k, icon, 30, 16) : ''}
    <span style="display:flex;flex-direction:column;gap:1px;flex:1;min-width:0;">
      <span style="font-weight:600;font-size:13px;">${head}</span>
      ${sub ? `<span style="font-size:12px;color:${c.muted};line-height:1.4;">${sub}</span>` : ''}
    </span>
    ${right || ''}
  </div>`;
}

function splitBar(k, parts, h = 14) {
  const { c } = k;
  return `<div style="display:flex;height:${h}px;border-radius:${c.square ? 0 : h / 2}px;overflow:hidden;background:${c.track};border:${c.trackBorder};">${parts.map(([f, col]) =>
    `<span style="width:${(Math.max(0, Math.min(1, f)) * 100).toFixed(2)}%;background:${col};${c.mono || c.classic ? 'border-right:1px solid #000000;' : ''}"></span>`).join('')}</div>`;
}
const legend = (k, items) => `<div style="display:flex;flex-wrap:wrap;gap:6px 14px;font-size:11.5px;color:${k.c.muted};">${items.map(([col, label]) =>
  `<span style="display:inline-flex;align-items:center;gap:6px;"><span style="width:9px;height:9px;border-radius:${k.c.square ? 0 : 3}px;background:${col};${k.c.mono || k.c.classic ? 'border:1px solid #000000;' : ''}"></span>${label}</span>`).join('')}</div>`;
const fillOf = (k) => (k.c.mono ? 'repeating-linear-gradient(45deg, #000000 0 3px, #FFFFFF 3px 5px)' : k.c.classic ? k.c.accent : k.c.fill);
const otherOf = (k) => (k.c.mono ? '#000000' : k.c.dark ? 'rgba(255,255,255,0.42)' : k.c.classic ? '#7B7F8C' : '#94A3B8');

// A small Mac window holding a picture of Zirah
function macMini(k, img, w, h, extra = '') {
  const tb = Math.round(h * 0.075), dot = Math.max(5, Math.round(tb * 0.42));
  return `<div aria-hidden="true" style="position:relative;width:${w}px;height:${h}px;flex-shrink:0;border-radius:${Math.round(w * 0.025)}px;overflow:hidden;background:#ECECEE;box-shadow:0 0 0 1px rgba(0,0,0,0.18), 0 ${Math.round(h * 0.05)}px ${Math.round(h * 0.12)}px rgba(15,23,42,0.30);">
    <div style="height:${tb}px;display:flex;align-items:center;gap:${Math.round(dot * 0.7)}px;padding:0 ${Math.round(dot * 1.2)}px;background:${k.c.dark ? 'linear-gradient(180deg,#38383B,#2C2C2F)' : 'linear-gradient(180deg,#F3F3F5,#E4E4E7)'};border-bottom:1px solid ${k.c.dark ? 'rgba(0,0,0,0.5)' : 'rgba(0,0,0,0.12)'};">
      <span style="width:${dot}px;height:${dot}px;border-radius:50%;background:#FF5F57;"></span><span style="width:${dot}px;height:${dot}px;border-radius:50%;background:#FEBC2E;"></span><span style="width:${dot}px;height:${dot}px;border-radius:50%;background:#28C840;"></span>
      <span style="flex:1;text-align:center;font:600 ${Math.max(8, Math.round(tb * 0.48))}px -apple-system, 'Inter', sans-serif;color:${k.c.dark ? '#E5E5E7' : '#3A3A3C'};margin-right:${dot * 4}px;">Zirah</span>
    </div>
    <div style="position:absolute;left:0;right:0;bottom:0;top:${tb}px;background:url(${img}) center / cover no-repeat;${k.c.mono ? 'filter:grayscale(1) contrast(1.15);' : ''}${extra}"></div>
  </div>`;
}
// The picture of Zirah in its chosen look (the page may wear Glass for dark)
const firstLook = (k) => FIRST_LOOK[k.chosen || k.name][0];

function stages(k, at, names) {
  const { c } = k;
  return `<ol aria-label="Stages" style="margin:0;padding:0;list-style:none;display:flex;align-items:center;gap:8px;font-size:12px;">${names.map((label, i) => {
    const icon = i < at ? svg(ICON.check, 12, c.ok, 3.2) : i === at ? spinner(11, c.accent, 3.4)
      : `<span style="width:8px;height:8px;box-sizing:border-box;border-radius:${c.dotR};border:1.5px solid ${c.faint};"></span>`;
    return `<li style="display:flex;align-items:center;gap:5px;color:${i > at ? c.faint : i === at ? c.text : c.muted};font-weight:${i === at ? 600 : 400};"><span aria-hidden="true" style="width:12px;height:12px;display:flex;align-items:center;justify-content:center;">${icon}</span>${label}</li>`;
  }).join(`<li aria-hidden="true" style="width:10px;height:1px;background:${c.line};"></li>`)}</ol>`;
}

function bigProgress(k, head, line, pct, stageList) {
  const { c } = k;
  const known = pct != null;
  return `<div style="display:flex;flex-direction:column;gap:10px;flex-shrink:0;">
      <div style="display:flex;align-items:flex-end;gap:12px;">
        <span style="display:flex;flex-direction:column;gap:4px;flex:1;min-width:0;">
          <h2 style="font-size:20px;line-height:1.2;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};">${esc(head)}</h2>
          <span aria-live="polite" style="color:${c.muted};font-size:12.5px;font-variant-numeric:tabular-nums;">${esc(line)}</span>
        </span>
        ${known ? `<span style="font-size:34px;line-height:1;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.02em'};font-variant-numeric:tabular-nums;">${pct}%</span>` : spinner(26, c.accent, 3)}
      </div>
      <div class="bar" role="progressbar" aria-valuenow="${pct || 0}" style="height:10px;box-sizing:border-box;border-radius:${c.square ? 0 : 5}px;background:${c.track};border:${c.trackBorder};overflow:hidden;">
        <span class="${c.mono || c.classic ? '' : 'sheen'}" style="display:block;height:100%;width:${known ? pct : 0}%;background:${c.fill};--fill:${c.fill};border-radius:inherit;"></span>
      </div>
      ${stageList}
    </div>`;
}

function showcase(k) {
  const { c } = k;
  const i = slide % SLIDES.length;
  const dots = SLIDES.map((s, n) => `<span style="width:${n === i ? 18 : 7}px;height:7px;border-radius:${c.square ? 0 : 4}px;background:${n === i ? '#FFFFFF' : 'rgba(255,255,255,0.5)'};"></span>`).join('');
  return `<figure style="position:relative;margin:0;flex:1 1 auto;min-height:150px;border-radius:${c.cr}px;overflow:hidden;background:#0B1220;border:${c.mono || c.classic ? '1px solid #000000' : 'none'};box-shadow:${c.mono || c.classic ? 'none' : c.dark ? '0 0 0 1px rgba(255,255,255,0.2), 0 12px 30px rgba(0,0,0,0.4)' : '0 0 0 1px rgba(15,23,42,0.08), 0 12px 30px rgba(15,23,42,0.18)'};">
    <img class="slide" src="${SLIDES[i][0]}" alt="${esc(SLIDES[i][1])}" style="position:absolute;inset:0;width:100%;height:100%;object-fit:cover;object-position:${SLIDES[i][3] || '50% 30%'};${c.mono ? 'filter:grayscale(1) contrast(1.15);' : ''}">
    <figcaption style="position:absolute;left:0;right:0;bottom:0;padding:46px 18px 14px;display:flex;align-items:flex-end;gap:16px;background:linear-gradient(180deg, rgba(2,6,23,0) 0%, rgba(2,6,23,0.55) 45%, rgba(2,6,23,0.82) 100%);color:#FFFFFF;">
      <span style="flex:1;display:flex;flex-direction:column;gap:3px;min-width:0;">
        <span style="font-size:10.5px;font-weight:600;letter-spacing:0.08em;text-transform:uppercase;opacity:0.75;">While you wait · Zirah</span>
        <span style="font-size:16px;font-weight:600;">${esc(SLIDES[i][1])}</span>
        <span style="font-size:12.5px;line-height:1.45;opacity:0.9;">${esc(SLIDES[i][2])}</span>
      </span>
      <span style="display:flex;gap:5px;padding-bottom:4px;">${dots}</span>
    </figcaption>
  </figure>`;
}

function looksPicker(k, note) {
  const { c } = k;
  const looks = LOOK_NAMES.map((name) => {
    const t = THEMES[name], on = name === k.chosen;
    return `<button type="button" aria-label="${esc(name)}" aria-pressed="${on}" data-act="look" data-arg="${esc(name)}" class="look" style="position:relative;width:100%;height:46px;padding:0;border-radius:${c.square ? 0 : 7}px;overflow:hidden;background:url(look/look-${LOOK_KEY[name]}.jpg) center / cover no-repeat, ${t.wall};
      border:${on ? `2px solid ${c.mono ? '#000000' : c.accent}` : `1px solid ${c.dark ? 'rgba(255,255,255,0.3)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.15)'}`};box-shadow:${on && !c.mono && !c.classic ? '0 0 0 3px ' + rgba(c.accent, 0.25) : 'none'};"></button>`;
  }).join('');
  return `<div style="display:flex;flex-direction:column;gap:8px;">
      <span style="display:flex;align-items:baseline;gap:6px;"><span style="font-size:12px;font-weight:600;">Zirah’s look</span><span style="font-size:11.5px;color:${c.railMuted};">· ${esc(k.chosen)}</span></span>
      <div role="group" aria-label="Zirah’s look" style="display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:7px;">${looks}</div>
      <span style="font-size:11.5px;line-height:1.45;color:${c.railMuted};">${esc(note)}</span>
    </div>`;
}

function railHead(k, sub) {
  return `<div style="display:flex;align-items:center;gap:12px;">${mark(k, 50)}
      <span style="display:flex;flex-direction:column;gap:1px;min-width:0;"><h1 style="font-size:24px;line-height:1.05;font-weight:700;letter-spacing:${k.c.mono ? 0 : '-0.02em'};">Zirah</h1><span style="font-size:13px;color:${k.c.railMuted};font-weight:500;">${sub}</span></span></div>`;
}
const railBox = (k, inner) => `<aside style="display:flex;flex-direction:column;gap:20px;min-height:0;box-sizing:border-box;padding:20px 18px 18px;border-radius:${k.c.r}px;background:${k.c.railBg};border:${k.c.railBorder};box-shadow:${k.c.railShadow};-webkit-backdrop-filter:${k.c.blur};backdrop-filter:${k.c.blur};color:${k.c.railText};">${inner}</aside>`;

// ------------------------------------------------------------ setup
const releaseName = () => (S.releaseInfo && S.releaseInfo.name) || S.name || 'Zirah';
const releaseDownload = () => (S.releaseInfo && S.releaseInfo.image && S.releaseInfo.image.download) || 0;
const releaseSize = () => (S.releaseInfo && S.releaseInfo.image && S.releaseInfo.image.size) || 0;
const STEP_PHASE = { welcome: 1, downloading: 1, checkingFile: 1, noSpace: 1, notThisMac: 1, failed: 1, fromMac: 2, settingUp: 3 };

function setupWelcome(k) {
  const { c } = k;
  const m = S.mac;
  const dl = releaseDownload();
  const memGB = (S.mac.settings && S.mac.settings.memoryGB) || 4;
  const need = [
    [ICON.download, 'Download', dl ? `${gb(dl)}, once` : 'About 1.5 GB, once', 'After that Zirah updates itself, in smaller pieces.'],
    [ICON.drive, 'Space on this Mac', `About ${gb(releaseSize() || 6e9)} to start`, `Grows as you add files, up to 64 GB. This Mac has ${gb(m.free || 0)} free.`],
    [ICON.memory, 'Memory', `${memGB} GB while it’s open`, `Of this Mac’s ${gib(m.memory || 0)} GB. None while Zirah is closed.`]
  ].map(([icon, head, big, sub]) => card(k, `
      <span style="display:flex;align-items:center;gap:8px;">${tile(k, icon, 26, 14)}<span style="font-size:12px;font-weight:600;color:${c.muted};">${head}</span></span>
      <span style="font-size:16px;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.01em'};">${big}</span>
      <span style="font-size:12px;line-height:1.45;color:${c.muted};">${sub}</span>`, 'padding:12px 14px;display:flex;flex-direction:column;gap:6px;')).join('');
  const r = S.releaseInfo || {};
  const status = {
    looking: [spinner(16, c.accent, 3), 'Looking for the newest Zirah…', 'On Zirah’s GitHub page, checked against its two signatures.'],
    ready: [mark(k, 38), releaseName(), `${r.built ? 'Built ' + fmtDate(r.built) + ' · ' : ''}signed by Zirah${r.from && r.from.why !== 'release' ? ' · ' + r.from.words : ''}`],
    none: [svg(ICON.info, 24, c.muted, 2), 'Not published yet', 'Zirah for Apple silicon isn’t on the download page yet. If you have a Zirah image for arm64, use it below.'],
    noMac: [svg(ICON.info, 24, c.muted, 2), `${releaseName()} has no Apple-silicon version`, 'The newest release is for Intel and AMD PCs only. Try again when the next one is out, or use a file you have.'],
    offline: [svg(ICON.warn, 24, c.warn.icon, 2), 'Couldn’t reach Zirah’s download page', S.why || 'Check the Mac is online, then try again.']
  }[S.release || 'looking'];
  return `
    ${title(k, 'Zirah on your Mac', 'Zirah runs in its own window, beside your Mac apps. It keeps everything in one disk file of its own, so nothing else on your Mac changes, and you can remove it any time.')}
    <div style="display:flex;gap:18px;align-items:center;flex-shrink:0;">
      ${macMini(k, firstLook(k), 300, 196)}
      ${card(k, `
        <span style="display:flex;align-items:center;gap:10px;">${status[0]}<span style="display:flex;flex-direction:column;gap:1px;min-width:0;"><span style="font-size:16px;font-weight:700;">${esc(status[1])}</span><span style="font-size:12px;color:${c.muted};line-height:1.45;">${esc(status[2])}</span></span></span>
        <span style="font-size:12.5px;line-height:1.5;">For Macs with Apple silicon (M1 or newer) and macOS 14 or newer.</span>
        ${r.stage ? `<span style="font-size:12px;line-height:1.5;color:${c.muted};">${esc(stageNote(r.stage, true))}</span>` : ''}
        ${S.release === 'offline' ? `<span>${button(k, 'Try again', 'retry', 'secondary', { small: true, icon: ICON.refresh })}</span>` : ''}`, 'flex:1;min-width:0;padding:14px 16px;display:flex;flex-direction:column;gap:8px;')}
    </div>
    <div style="display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px;flex-shrink:0;">${need}</div>`;
}

function setupDownloading(k) {
  const at = { list: 0, downloading: 1, checking: 2 }[S.stage] ?? 0;
  const total = S.total || 0, done = S.done || 0;
  const pct = total ? Math.floor((done / total) * 100) : null;
  const line = at === 0 ? 'Fetching the signed list of files…'
    : at === 2 ? 'Checking each file against the signed list…'
      : total ? `${gb(done)} of ${gb(total)}${S.rate ? ' · ' + fmtRate(S.rate) + ' · ' + fmtLeft(total - done, S.rate) : ''}` : 'Starting…';
  // Where it comes from, when that isn't Zirah's releases on GitHub
  const from = S.from && S.fromWhy !== 'release' ? muted(k, `${S.from}. Every byte is still checked against Zirah’s signatures.`, 'font-size:12px;line-height:1.5;flex-shrink:0;') : '';
  return `${bigProgress(k, `Downloading ${releaseName()}`, line, pct, stages(k, at, ['Signed list', 'Downloading', 'Checked']))}
    ${from}
    ${showcase(k)}
    ${muted(k, 'Deleted once Zirah is set up. If the download stops, even after a restart, it carries on where it left off.', 'font-size:12px;line-height:1.5;flex-shrink:0;')}`;
}

function setupChecking(k) {
  return `${bigProgress(k, 'Looking at your file', S.file || '', null, '')}
    ${muted(k, 'Is it Zirah for Apple silicon, is it complete, and is it signed by Zirah?', 'font-size:12.5px;')}`;
}

function setupFromMac(k) {
  const { c } = k;
  const m = S.mac, s = m.settings || {};
  const chips = [m.languageName, m.keyboard ? m.keyboard.toUpperCase() + ' keyboard' : '', m.city ? m.city + ' time' : '', s.followDark ? 'Dark when the Mac is' : '']
    .filter(Boolean).map((t) => `<span style="padding:4px 9px;border-radius:${c.chipR + 6}px;background:${c.chipBg};border:${c.chipBorder};font-size:11.5px;font-weight:600;white-space:nowrap;">${esc(t)}</span>`).join('');
  const flow = `<div aria-hidden="true" style="display:flex;align-items:center;gap:12px;flex-shrink:0;padding:7px 14px;border-radius:${c.cr}px;background:${c.selTint};border:${c.mono || c.classic ? '1px solid #000000' : 'none'};">
      <span style="display:flex;flex-direction:column;align-items:center;gap:3px;color:${c.muted};font-size:11px;font-weight:600;">${svg(ICON.laptop, 30, c.text, 1.6)}Your Mac</span>
      <span style="flex:1;display:flex;flex-wrap:wrap;gap:6px;justify-content:center;">${chips}</span>
      ${svg(ICON.arrow, 20, c.muted, 2)}
      <span style="display:flex;flex-direction:column;align-items:center;gap:3px;color:${c.muted};font-size:11px;font-weight:600;">${mark(k, 34)}Zirah</span>
    </div>`;
  const mems = [2, 4, 6, 8].filter((n) => n * 2 ** 30 < (m.memory || 16 * 2 ** 30)).map((n) => [String(n), `${n} GB`]);
  const folders = (s.folders || []);
  const rows = [
    [ICON.globe, 'Language and region', `${esc(m.languageName || '')}, as on your Mac. Zirah’s Welcome shows it first, to change if you like.`, ''],
    [ICON.keyboard, 'Keyboard', m.keyboard ? `${esc(m.keyboard.toUpperCase())}, as on your Mac. ⌘ works as on a Mac.` : 'Zirah’s Welcome asks which. ⌘ works as on a Mac.', ''],
    [ICON.clock, 'Time zone', `${esc(m.city || m.timeZone || '')}. Follows your Mac when you travel.`, toggle(k, !!s.followTimeZone, 'Follow the Mac’s time zone', 'followTimeZone')],
    [ICON.moon, 'Light or dark', 'Zirah turns dark when your Mac does.', toggle(k, !!s.followDark, 'Follow the Mac’s light or dark', 'followDark')],
    [ICON.memory, 'Memory', 'Change it any time in Settings.', segmented(k, mems, String(s.memoryGB || 4), 'memory')],
    [ICON.folder, 'Mac folders', folders.length ? folders.map((f) => esc(f.name)).join(', ') + ': Zirah can read them.' : 'None: Zirah sees no Mac files until you share a folder.',
      button(k, 'Share a folder…', 'shareFolder', 'secondary', { small: true })]
  ];
  return `${title(k, 'From your Mac', 'Zirah starts with your Mac’s settings. Change any of them now, or later in Zirah.')}
    ${S.signed === false ? banner(k, 'warn', 'This file isn’t signed by Zirah', 'Use it only if you made it yourself, or got it from someone you trust.') : ''}
    ${flow}
    ${card(k, rows.map((r, i) => row(k, r[0], r[1], r[2], r[3], i === rows.length - 1, true)).join(''), 'flex-shrink:0;')}`;
}

function setupSettingUp(k) {
  const { c } = k;
  const at = { checking: 0, unpacking: 1, copying: 1, starting: 2 }[S.stage] ?? 0;
  const total = S.total || 0, done = S.done || 0;
  const pct = at === 2 ? 100 : total ? Math.floor((done / total) * 100) : null;
  const line = at === 0 ? 'Checking the image against Zirah’s signatures…'
    : at === 1 ? `${S.stage === 'copying' ? 'Copying' : 'Unpacking'} Zirah onto its own disk${total ? ` · ${gb(done)} of ${gb(total)}` : ''}` : 'Starting Zirah…';
  return `${bigProgress(k, 'Setting up Zirah', line, pct, stages(k, at, ['Check', S.stage === 'copying' ? 'Copy' : 'Unpack', 'First start']))}
    <div style="flex:1;min-height:0;display:flex;align-items:center;justify-content:center;gap:22px;">
      ${macMini(k, firstLook(k), 330, 216, 'opacity:0.55;')}
      <span style="display:flex;flex-direction:column;gap:8px;max-width:240px;">
        <span style="font-size:15px;font-weight:600;">Zirah opens in its own window</span>
        <span style="font-size:12.5px;line-height:1.5;color:${c.muted};">Welcome then asks your name and a password, and you’re in. Your Mac stays usable meanwhile.</span>
        <span style="font-size:12px;line-height:1.5;color:${c.muted};">Nothing is ${S.stage === 'copying' ? 'copied' : 'unpacked'} before the image passes its checks.</span>
      </span>
    </div>`;
}

function setupNoSpace(k) {
  const { c } = k;
  const m = S.mac;
  const total = m.total || 1, free = m.free || 0, need = m.need || 10e9;
  return `${title(k, 'Not enough space on this Mac', `Zirah needs about ${gb(need)} free to set up: the download, which is deleted afterwards, and Zirah’s own disk.`)}
    ${card(k, `<span style="display:flex;justify-content:space-between;font-size:12.5px;"><span style="font-weight:600;">This Mac · ${gb(total)}</span><span style="color:${c.muted};">${gb(free)} free</span></span>
      ${splitBar(k, [[1 - free / total, otherOf(k)], [free / total, c.mono ? '#FFFFFF' : c.ok]], 18)}
      ${legend(k, [[otherOf(k), 'Used by your Mac'], [c.mono ? '#FFFFFF' : c.ok, `Free: ${gb(free)}`], [c.dz.icon, `Zirah needs ${gb(need)}`]])}`, 'padding:14px 16px;display:flex;flex-direction:column;gap:10px;flex-shrink:0;')}
    ${banner(k, 'warn', `Free about ${gb(Math.max(need - free, 1e9))}, then try again`, 'Your Mac’s Storage settings show what’s taking the space, with tips to make room.')}`;
}

function setupNotThisMac(k) {
  const { c } = k;
  const m = S.mac;
  return `${title(k, 'Zirah for Mac needs Apple silicon', 'It’s made for Macs with Apple silicon (M1 or newer) running macOS 14 or newer. This Mac has an Intel processor.')}
    ${card(k, row(k, ICON.chip, 'Processor', `${esc(m.chip || 'Intel')} · Zirah needs Apple silicon (M1 or newer)`, `<span style="color:${c.dz.icon};font-weight:600;font-size:12px;white-space:nowrap;">${svg(ICON.close, 14, c.dz.icon, 2.6, 'style="vertical-align:-3px"')} Not this Mac</span>`)
      + row(k, ICON.laptop, 'macOS', `macOS ${esc(m.macOS || '')}`, `<span style="color:${c.ok};font-weight:600;font-size:12px;">${svg(ICON.check, 14, c.ok, 2.8, 'style="vertical-align:-3px"')} OK</span>`, true), 'flex-shrink:0;')}
    ${muted(k, 'Zirah itself also starts from a USB stick on most PCs. Zirah USB Maker, on the same download page, makes one.', 'font-size:12.5px;line-height:1.5;')}`;
}

function setupFailed(k) {
  return `${title(k, 'That didn’t work', 'Nothing on your Mac was changed.')}
    ${banner(k, 'danger', S.why || 'Something went wrong.', S.detail || '')}
    ${muted(k, S.code === 'download' || S.code === 'io' ? 'A download that stopped carries on where it left off when you try again.' : '', 'font-size:12.5px;line-height:1.5;')}`;
}

const SETUP = { welcome: setupWelcome, downloading: setupDownloading, checkingFile: setupChecking, fromMac: setupFromMac, settingUp: setupSettingUp,
  noSpace: setupNoSpace, notThisMac: setupNotThisMac, failed: setupFailed };

function setupRail(k) {
  const { c } = k;
  const phase = STEP_PHASE[S.step] || 1;
  const pctDl = S.total ? Math.floor((S.done / S.total) * 100) : 0;
  const subs = [
    S.step === 'downloading' ? `Downloading · ${pctDl}%` : phase > 1 ? (S.signed === false ? 'Your own file' : 'Downloaded and checked') : S.release === 'ready' ? `${releaseName()} · ${gb(releaseDownload())}` : 'Zirah for Apple silicon',
    phase > 2 ? 'Taken from your Mac' : phase === 2 ? 'Check what Zirah takes' : 'Language, keyboard, size',
    phase === 3 ? (S.stage === 'starting' ? 'Starting' : 'Setting up') : 'About a minute'
  ];
  const problem = ['noSpace', 'notThisMac', 'failed'].includes(S.step);
  const items = ['Download', 'From your Mac', 'Start'].map((label, i) => {
    const n = i + 1, done = n < phase, cur = n === phase, failed = cur && problem;
    const dot = `<span style="width:26px;height:26px;box-sizing:border-box;border-radius:${c.dotR};display:flex;align-items:center;justify-content:center;font-size:12px;font-weight:700;flex-shrink:0;position:relative;z-index:1;
      background:${failed && !c.mono ? c.dz.icon : cur ? (c.mono ? '#000000' : c.accent) : done ? (c.mono ? '#FFFFFF' : c.ok) : c.dark ? 'rgba(255,255,255,0.08)' : c.mono || c.classic ? '#FFFFFF' : 'rgba(255,255,255,0.7)'};
      color:${cur || done ? (c.mono && done ? '#000000' : '#FFFFFF') : c.railMuted};
      border:${cur ? 'none' : done ? (c.mono ? '1.5px solid #000000' : 'none') : '1.5px solid ' + (c.dark ? 'rgba(255,255,255,0.35)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.18)')};
      box-shadow:${cur && !c.mono && !c.classic ? '0 0 0 4px ' + rgba(failed ? '#DC2626' : c.accent, c.dark ? 0.3 : 0.18) : 'none'};">${done ? svg(ICON.check, 13, 'currentColor', 3.2) : failed ? '!' : n}</span>`;
    return `<li style="display:flex;gap:12px;align-items:flex-start;position:relative;padding-bottom:${i < 2 ? 18 : 0}px;">
      ${i < 2 ? `<span aria-hidden="true" style="position:absolute;left:12px;top:26px;bottom:0;width:2px;background:${done ? (c.mono ? '#000000' : c.ok) : c.dark ? 'rgba(255,255,255,0.2)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.12)'};"></span>` : ''}
      ${dot}
      <span style="display:flex;flex-direction:column;gap:2px;min-width:0;padding-top:3px;">
        <span style="font-size:13.5px;font-weight:${cur ? 700 : 600};color:${cur || done ? c.railText : c.railMuted};">${label}</span>
        <span style="font-size:12px;color:${c.railMuted};white-space:nowrap;overflow:hidden;text-overflow:ellipsis;max-width:178px;">${esc(failed ? (S.step === 'noSpace' ? 'Needs more free space' : S.step === 'notThisMac' ? 'Needs Apple silicon' : 'Didn’t work') : subs[i])}</span>
      </span></li>`;
  }).join('');
  return railBox(k, `${railHead(k, 'for Mac')}<ol style="margin:0;padding:0;list-style:none;display:flex;flex-direction:column;">${items}</ol><span style="flex-grow:1"></span>${looksPicker(k, 'Zirah starts in this look. Change it any time in Zirah.')}`);
}

function setupFooter(k) {
  const ready = S.release === 'ready';
  const f = {
    welcome: [[button(k, 'Use a file you have…', 'useFile')], [button(k, 'Download Zirah', 'download', 'primary', { icon: ICON.download, disabled: !ready })]],
    downloading: [[button(k, 'Stop', 'stop')], []],
    checkingFile: [[], []],
    fromMac: [[button(k, 'Back', 'back')], [button(k, 'Set up Zirah', 'setUp', 'primary')]],
    settingUp: [[], []],
    noSpace: [[button(k, 'Open Storage settings', 'storage')], [button(k, 'Try again', 'back', 'primary')]],
    notThisMac: [[button(k, 'Open the download page', 'website')], [button(k, 'Quit', 'quit', 'primary')]],
    failed: [[button(k, 'Back', 'back')], [button(k, 'Try again', 'retry', 'primary')]]
  }[S.step] || [[], []];
  return `<div style="display:flex;align-items:center;gap:8px;flex-shrink:0;padding:14px 0 16px;border-top:1px solid ${k.c.line};min-height:34px;">${f[0].join('')}<span style="flex-grow:1"></span>${f[1].join('')}</div>`;
}

// ------------------------------------------------------------ settings
const SETTINGS = {
  share: ['This Mac’s share', ICON.memory, setShare],
  folders: ['Shared folders', ICON.folder, setFolders],
  keys: ['Copy, paste and keys', ICON.keyboard, setKeys],
  display: ['Display', ICON.monitor, setDisplay],
  about: ['Zirah for Mac', ICON.info, setAbout]
};

function setShare(k) {
  const { c } = k;
  const s = S.settings, m = S.mac, run = S.running || {};
  const memTotal = m.memory || 16 * 2 ** 30;
  const mems = [2, 4, 6, 8, 12, 16].filter((n) => n * 2 ** 30 < memTotal * 0.75 || n === 2).map((n) => [String(n), `${n} GB`]);
  const used = Math.max(0, (m.used || 0) - (run.on ? (run.memoryGB || 0) * 2 ** 30 : 0));
  const mine = s.memoryGB * 2 ** 30;
  const cores = m.cores || 8;
  const coreOpts = [2, 4, 6, 8, 10, 12].filter((n) => n <= cores).map((n) => [String(n), String(n)]);
  const coreBar = Array.from({ length: cores }, (_, i) => `<span style="flex:1;height:26px;border-radius:${c.square ? 0 : 5}px;background:${i < s.cpus ? (c.mono ? '#000000' : c.accent) : c.track};border:${c.mono || c.classic ? '1px solid #000000' : 'none'};"></span>`).join('');
  const diskUsed = (S.disk && S.disk.used) || 0, limit = (s.diskGB || 64) * 2 ** 30;
  const waiting = run.on && (run.memoryGB !== s.memoryGB || run.cpus !== s.cpus || run.microphone !== s.microphone);
  return `${title(k, 'This Mac’s share', 'What Zirah may use while it’s open. When you quit, Zirah is saved to its disk and gives all of it back.')}
    ${waiting ? `<div style="display:flex;align-items:center;gap:12px;padding:10px 14px;border-radius:${c.ir}px;background:${c.warn.bg};border:${c.warn.border};color:${c.warn.text};flex-shrink:0;">${svg(ICON.info, 18, c.warn.icon, 2)}<span style="flex:1;line-height:1.45;">Zirah uses ${run.memoryGB} GB and ${run.cpus} cores until it starts again.</span>${button(k, 'Restart Zirah…', 'restart', 'secondary', { small: true })}</div>` : ''}
    ${card(k, `<span style="display:flex;align-items:center;gap:10px;">${tile(k, ICON.memory, 28, 15)}<span style="font-weight:600;flex:1;">Memory</span>${segmented(k, mems, String(s.memoryGB), 'memory')}</span>
      ${splitBar(k, [[used / memTotal, otherOf(k)], [mine / memTotal, fillOf(k)]], 14)}
      ${legend(k, [[otherOf(k), `macOS and your apps now: ${gb(used)}`], [c.mono ? '#000000' : c.accent, `Zirah: ${s.memoryGB} GB`], [c.track, `Free: ${gb(Math.max(0, memTotal - used - mine))} of ${gib(memTotal)} GB`]])}`, 'padding:12px 14px;display:flex;flex-direction:column;gap:9px;flex-shrink:0;')}
    ${card(k, `<span style="display:flex;align-items:center;gap:10px;">${tile(k, ICON.chip, 28, 15)}<span style="font-weight:600;flex:1;">Processor cores</span>${segmented(k, coreOpts, String(s.cpus), 'cpus')}</span>
      <span style="display:flex;gap:4px;">${coreBar}</span>
      ${muted(k, `Up to ${s.cpus} of this Mac’s ${cores} cores. When Zirah is idle it uses almost none.`, 'font-size:12px;')}`, 'padding:12px 14px;display:flex;flex-direction:column;gap:9px;flex-shrink:0;')}
    ${card(k, `<span style="display:flex;align-items:center;gap:10px;">${tile(k, ICON.drive, 28, 15)}<span style="font-weight:600;flex:1;">Zirah’s disk</span>${button(k, 'Show in Finder', 'showHome', 'secondary', { small: true })}</span>
      ${splitBar(k, [[diskUsed / limit, fillOf(k)]], 14)}
      ${legend(k, [[c.mono ? '#000000' : c.accent, `${gb(diskUsed)} used on your Mac`], [c.track, `Can grow to ${s.diskGB || 64} GB · ${gb(m.free || 0)} free on this Mac`]])}`, 'padding:12px 14px;display:flex;flex-direction:column;gap:9px;flex-shrink:0;')}
    ${muted(k, 'Memory and cores change the next time Zirah starts. Space Zirah frees inside goes back to your Mac.', 'font-size:12px;line-height:1.5;')}`;
}

function setFolders(k) {
  const { c } = k;
  const folderSvg = (s) => `<svg width="${s}" height="${s}" viewBox="0 0 24 24" aria-hidden="true"><path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z" fill="${c.mono ? '#FFFFFF' : c.classic ? '#D9C27A' : '#60A5FA'}" stroke="${c.mono || c.classic ? '#000000' : '#2563EB'}" stroke-width="1"/></svg>`;
  const folders = S.settings.folders || [];
  const names = folders.length ? folders.slice(0, 2).map((f) => f.name) : ['Downloads', 'Projects'];
  const pic = `<div aria-hidden="true" style="display:flex;align-items:center;gap:16px;flex-shrink:0;padding:12px 16px;border-radius:${c.cr}px;background:${c.selTint};border:${c.mono || c.classic ? '1px solid #000000' : 'none'};${folders.length ? '' : 'opacity:0.75;'}">
      <span style="display:flex;gap:10px;">${names.map((n) => `<span style="display:flex;flex-direction:column;align-items:center;gap:2px;font-size:11px;font-weight:600;max-width:70px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${folderSvg(40)}${esc(n)}</span>`).join('')}</span>
      <span style="display:flex;flex-direction:column;align-items:center;font-size:10.5px;color:${c.muted};gap:2px;">${svg(ICON.arrow, 22, c.muted, 2)}shared</span>
      <span style="flex:1;display:flex;border-radius:${c.ir}px;overflow:hidden;box-shadow:0 0 0 1px ${c.line};background:${c.cardBg};height:104px;">
        <span style="width:120px;padding:8px 10px;display:flex;flex-direction:column;gap:1px;background:${c.dark ? 'rgba(255,255,255,0.06)' : c.chipBg};">
          <span style="font-size:10px;font-weight:700;color:${c.muted};">Places</span><span style="font-size:11px;color:${c.muted};">Home</span><span style="font-size:11px;color:${c.muted};">Documents</span>
          <span style="font-size:10px;font-weight:700;color:${c.muted};margin-top:4px;">Mac</span>
          ${names.map((n) => `<span style="font-size:11px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(n)}</span>`).join('')}
        </span>
        <span style="flex:1;padding:8px 10px;font-size:11px;color:${c.muted};display:flex;align-items:center;gap:8px;">${svg(ICON.folder, 18, c.accent, 1.8)}Zirah’s Files, with the Mac’s folders in the side bar</span>
      </span>
    </div>`;
  const rows = folders.map((f) => `<div style="display:flex;align-items:center;gap:12px;padding:9px 14px;border-bottom:1px solid ${c.line};">${folderSvg(30)}
      <span style="display:flex;flex-direction:column;gap:1px;flex:1;min-width:0;"><span style="font-weight:600;">${esc(f.name)}${f.missing ? ` <span style="color:${c.warn.icon};font-weight:500;font-size:12px;">· not found on this Mac</span>` : ''}</span><span style="font-size:11.5px;color:${c.muted};font-family:${c.monoFont};white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${esc(f.path)}</span></span>
      ${segmented(k, [['read', 'Read only'], ['change', 'Read and change']], f.readOnly ? 'read' : 'change', 'folderMode:' + f.path)}
      <button type="button" aria-label="Stop sharing ${esc(f.name)}" data-act="unshare" data-arg="${esc(f.path)}" style="width:28px;height:28px;padding:0;border:none;background:transparent;color:${c.muted};display:flex;align-items:center;justify-content:center;">${svg(ICON.close, 14, 'currentColor', 2.4)}</button>
    </div>`).join('');
  return `${title(k, 'Shared folders', 'Zirah sees only the Mac folders listed here. They show up in Files under Mac, and nowhere else.')}
    ${pic}
    ${card(k, (rows || `<div style="padding:12px 14px;color:${c.muted};border-bottom:1px solid ${c.line};">No Mac folders are shared.</div>`) + `<div style="padding:10px 14px;display:flex;align-items:center;gap:10px;">${button(k, 'Share a folder…', 'shareFolder', 'secondary', { small: true, icon: ICON.plus })}</div>`, 'flex-shrink:0;')}
    ${muted(k, 'Read only is the safest: Zirah can open and copy the files but never change or delete them on your Mac. A change shows in Zirah at once.', 'font-size:12px;line-height:1.5;')}`;
}

function setKeys(k) {
  const { c } = k;
  const s = S.settings;
  const keys = (list) => list.map((x) => kbd(k, x)).join(' ');
  const pic = `<div aria-hidden="true" style="display:flex;align-items:center;justify-content:center;gap:14px;flex-shrink:0;padding:12px 16px;border-radius:${c.cr}px;background:${c.selTint};border:${c.mono || c.classic ? '1px solid #000000' : 'none'};">
      <span style="display:flex;flex-direction:column;align-items:center;gap:3px;font-size:11px;font-weight:600;color:${c.muted};">${svg(ICON.laptop, 34, c.text, 1.6)}Mac</span>
      <span style="display:flex;flex-direction:column;gap:5px;">
        <span style="display:flex;align-items:center;gap:6px;font-size:12px;">${kbd(k, '⌘C')} a photo in Safari ${svg(ICON.arrow, 16, c.accent, 2.2)} ${kbd(k, '⌘V')} into Zirah’s Paint</span>
        <span style="display:flex;align-items:center;gap:6px;font-size:12px;">${kbd(k, '⌘C')} a line in Zirah’s Terminal ${svg(ICON.arrow, 16, c.accent, 2.2)} ${kbd(k, '⌘V')} into Mail on the Mac</span>
      </span>
      <span style="display:flex;flex-direction:column;align-items:center;gap:3px;font-size:11px;font-weight:600;color:${c.muted};">${mark(k, 34)}Zirah</span>
    </div>`;
  const rows = [
    [ICON.copy, 'Copy on one, paste on the other', 'Text, pictures and links, both ways. What a password manager marks secret stays on the Mac.', toggle(k, !!s.clipboard, 'Share the clipboard', 'clipboard')],
    [ICON.drag, 'Drop files from Finder onto Zirah', 'They’re copied into Zirah’s Downloads. The Mac’s copies stay where they are.', toggle(k, !!s.drops, 'Drop files', 'drops')],
    [ICON.keyboard, '⌘ shortcuts go to Zirah', `While its window is in front: ${keys(['⌘C', '⌘V', '⌘W'])}, and ${kbd(k, '⌘Q')} closes the Zirah app in front. ${kbd(k, '⌥⌘Q')} quits Zirah itself. The Mac keeps ${keys(['⌘Tab', '⌘Space'])} and Mission Control.`, ''],
    [ICON.full, 'In full screen, those go to Zirah too', `Then ${kbd(k, '⌘Tab')} switches Zirah’s windows. ${kbd(k, '⌃⌘F')} leaves full screen.`, toggle(k, !!s.fullScreenKeys, 'Full screen keys', 'fullScreenKeys')],
    [ICON.mic, 'Microphone', 'Zirah can hear the Mac’s microphone, for calls and Recorder. macOS asks you first. Changes when Zirah next starts.', toggle(k, !!s.microphone, 'Microphone', 'microphone')]
  ];
  return `${title(k, 'Copy, paste and keys', 'Zirah and your Mac share one clipboard, and ⌘ works in Zirah as it does on your Mac.')}
    ${pic}
    ${card(k, rows.map((r, i) => row(k, r[0], r[1], r[2], r[3], i === rows.length - 1)).join(''), 'flex-shrink:0;')}`;
}

function setDisplay(k) {
  const s = S.settings;
  return `${title(k, 'Display', 'Zirah fills its window at your Mac’s own sharpness, and follows the window when you resize it.')}
    ${card(k, row(k, ICON.moon, 'Light or dark, as the Mac', 'Zirah turns dark when your Mac does, and light again with it.', toggle(k, !!s.followDark, 'Follow the Mac’s light or dark', 'followDark'))
      + row(k, ICON.clock, 'The Mac’s time zone', 'Zirah’s clock follows your Mac when you travel.', toggle(k, !!s.followTimeZone, 'Follow the Mac’s time zone', 'followTimeZone'))
      + row(k, ICON.monitor, 'Sharp', 'Every pixel of the window, as sharp as your Mac apps, on a Retina screen and on others.', '')
      + row(k, ICON.info, 'Effects: Basic', 'Your Mac’s virtual machines give Zirah no graphics card, so it draws without the blur behind panels. Everything else looks the same.', '')
      + row(k, ICON.full, 'Full screen', `Zirah covers the whole screen it’s on. ${kbd(k, '⌃⌘F')} or the power menu’s “Leave full screen” comes back.`, '', true), 'flex-shrink:0;')}`;
}

function setAbout(k) {
  const { c } = k;
  const m = S.mac;
  const used = gb((S.disk && S.disk.used) || 0);
  return `${title(k, 'Zirah for Mac', 'Zirah updates itself inside its window, as on any computer. This app only starts and holds it.')}
    ${card(k, `<span style="display:flex;align-items:center;gap:12px;">${mark(k, 46)}<span style="display:flex;flex-direction:column;gap:2px;flex:1;"><span style="font-size:16px;font-weight:700;">Zirah for Mac ${esc(S.app || '')}</span><span style="font-size:12px;color:${c.muted};">${S.zirah ? `Inside: Zirah ${esc(S.zirah)} · updated by Zirah itself` : 'Updated by Zirah itself'}</span></span>${button(k, 'Open the website', 'website', 'secondary', { small: true })}</span>
      ${muted(k, 'New versions of this app are on Zirah’s download page.', 'font-size:12px;line-height:1.5;')}`, 'padding:14px 16px;display:flex;flex-direction:column;gap:10px;flex-shrink:0;')}
    ${card(k, row(k, ICON.folder, 'Where Zirah lives on this Mac', `<span style="font-family:${c.monoFont};font-size:11.5px;">${esc((S.disk && S.disk.home) || '~/Library/Application Support/Zirah')}</span> · ${used}`, button(k, 'Show in Finder', 'showHome', 'secondary', { small: true }))
      + row(k, ICON.lock, 'FileVault', m.fileVault ? 'On: Zirah’s disk is locked with the Mac’s.' : 'Off: anyone with this Mac’s disk could read Zirah’s. Turn it on in Privacy & Security.',
        m.fileVault ? `<span style="color:${c.ok};font-weight:600;font-size:12px;">${svg(ICON.check, 14, c.ok, 2.8, 'style="vertical-align:-3px"')} On</span>` : button(k, 'Open Privacy & Security', 'fileVault', 'secondary', { small: true }), true), 'flex-shrink:0;')}
    <div style="display:flex;flex-direction:column;gap:10px;padding:14px 16px;border-radius:${c.cr}px;background:${c.dz.bg};border:${c.dz.border};color:${c.dz.text};flex-shrink:0;">
      <span style="display:flex;align-items:center;gap:10px;">${svg(ICON.trash, 20, c.dz.icon, 2)}<span style="font-weight:600;flex:1;">Uninstall Zirah from this Mac</span>${button(k, 'Uninstall Zirah…', 'remove', 'danger', { small: true })}</span>
      <span style="font-size:12.5px;line-height:1.5;">Zirah’s disk (${used}), this app’s settings and the app itself are deleted for good, not put in the Bin, so nothing of Zirah is left on this Mac. Files in shared Mac folders stay: to keep files that are only in Zirah, copy them into a shared folder first.</span>
    </div>`;
}

function settingsRail(k) {
  const { c } = k;
  const items = Object.entries(SETTINGS).map(([id, [label, icon]]) => {
    const on = id === S.page;
    return `<button type="button" aria-current="${on}" data-act="page" data-arg="${id}" style="display:flex;align-items:center;gap:10px;height:36px;padding:0 10px;border:${on && (c.mono || c.classic) ? '1px solid #000000' : 'none'};border-radius:${c.square ? 0 : 8}px;background:${on ? (c.mono ? '#000000' : c.dark ? 'rgba(255,255,255,0.16)' : c.classic ? '#FFFFFF' : rgba(c.accent, 0.12)) : 'transparent'};color:${on && c.mono ? '#FFFFFF' : c.railText};font:inherit;font-size:13px;font-weight:${on ? 600 : 500};text-align:left;">${svg(icon, 16, on && !c.mono && !c.dark && !c.classic ? c.accent : 'currentColor', 1.9)}${esc(label)}</button>`;
  }).join('');
  const run = S.running || {};
  const state = `<div style="display:flex;align-items:center;gap:8px;font-size:12px;color:${c.railMuted};"><span style="width:8px;height:8px;border-radius:${c.dotR};background:${run.on ? (c.mono ? '#000000' : c.ok) : c.faint};"></span>${run.on ? 'Zirah is running' : 'Zirah is off'}</div>`;
  return railBox(k, `${railHead(k, 'Settings')}<nav style="display:flex;flex-direction:column;gap:2px;margin-top:-4px;">${items}</nav><span style="flex-grow:1"></span>${state}`);
}

// ------------------------------------------------------------ the card over Zirah's screen
function renderCard() {
  const k = look();
  const { c } = k;
  const kinds = {
    paused: [mark(k, 56), 'Zirah is paused', 'Everything stays as you left it, and Zirah uses no processor time. Its memory stays set aside until you quit.', button(k, 'Carry on', 'resume', 'primary', { icon: ICON.play })],
    saving: [spinner(40, c.accent, 3), 'Saving Zirah', 'Zirah is saved as it is, with your apps and windows, and carries on from here the next time you open it.', ''],
    off: [mark(k, 64), 'Zirah is turned off', 'It starts in about 10 seconds. Your files and apps are on its disk, as you left them.', button(k, 'Start Zirah', 'start', 'primary', { icon: ICON.power })],
    failed: [svg(ICON.warn, 44, c.warn.icon, 2), 'Zirah stopped', S.why || 'Something stopped it.', button(k, 'Start again', 'start', 'primary', { icon: ICON.refresh }) + ' ' + button(k, 'Show start-up log', 'log')]
  }[S.card] || [mark(k, 56), 'Zirah', '', ''];
  const links = S.card === 'off' ? `<span style="font-size:12px;color:${c.muted};display:flex;gap:10px;"><a href="#" data-act="settings" data-arg="share" style="color:inherit;">Settings</a>·<a href="#" data-act="settings" data-arg="folders" style="color:inherit;">Shared folders</a></span>` : '';
  const backdrop = S.card === 'off' || S.card === 'failed' ? `background:${c.wall};${c.wallPixel ? 'image-rendering:pixelated;' : ''}` : 'background:rgba(8,12,24,0.55);';
  document.getElementById('app').innerHTML = `
    <div class="${c.dark ? 'dark' : ''}" style="position:fixed;inset:0;${backdrop}display:flex;align-items:center;justify-content:center;font-family:${c.font};font-size:13px;">
      <div role="dialog" aria-label="${esc(kinds[1])}" style="width:420px;max-width:calc(100vw - 40px);padding:26px 28px;display:flex;flex-direction:column;align-items:center;gap:12px;text-align:center;border-radius:${c.r}px;background:${c.sheetBg};border:${c.sheetBorder};box-shadow:${c.sheetShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.text};image-rendering:auto;">
        ${kinds[0]}<span style="font-size:20px;font-weight:600;">${esc(kinds[1])}</span>
        <span style="line-height:1.5;color:${c.muted};">${esc(kinds[2])}</span>
        <span style="display:flex;gap:8px;">${kinds[3]}</span>
        ${links}
      </div>
    </div>`;
}

// ------------------------------------------------------------ the frame
function render() {
  if (PAGE === 'card') { renderCard(); return; }
  const k = look();
  const { c } = k;
  const setup = PAGE === 'setup';
  const body = setup ? (SETUP[S.step] || setupWelcome)(k) : (SETTINGS[S.page] || SETTINGS.share)[2](k);
  const stripes = c.stripes && c.stripes !== 'transparent' ? `<div aria-hidden="true" style="flex-grow:1;height:11px;margin:0 8px;background:${c.stripes};"></div>` : '<span style="flex-grow:1"></span>';
  const scroll = document.querySelector('main > div');
  const keep = scroll ? scroll.scrollTop : 0;
  document.getElementById('app').innerHTML = `
  <div class="win ${c.dark ? 'dark' : ''}" style="position:relative;width:100vw;height:100vh;display:flex;flex-direction:column;box-sizing:border-box;overflow:hidden;background:${c.wall};${c.wallPixel ? 'image-rendering:pixelated;' : ''}color:${c.text};font-family:${c.font};font-size:13px;">
    <div style="display:flex;align-items:center;gap:8px;height:38px;flex-shrink:0;padding:0 14px 0 84px;box-sizing:border-box;background:${c.titleBg};border-bottom:${c.titleBorder};box-shadow:${c.titleShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.titleText};position:relative;z-index:2;">
      ${stripes}<span style="font-weight:600;">${setup ? 'Zirah for Mac' : 'Zirah Settings'}</span>${stripes}<span style="width:70px"></span>
    </div>
    <div style="flex-grow:1;min-height:0;display:grid;grid-template-columns:254px minmax(0,1fr);gap:14px;padding:14px;box-sizing:border-box;image-rendering:auto;">
      ${setup ? setupRail(k) : settingsRail(k)}
      <main style="display:flex;flex-direction:column;min-height:0;min-width:0;box-sizing:border-box;padding:22px 24px ${setup ? 0 : 20}px;border-radius:${c.r}px;background:${c.sheetBg};border:${c.sheetBorder};box-shadow:${c.sheetShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.text};">
        <div style="display:flex;flex-direction:column;gap:14px;flex-grow:1;min-height:0;overflow:${setup ? 'hidden' : 'auto'};">${body}</div>
        ${setup ? setupFooter(k) : ''}
      </main>
    </div>
  </div>`;
  const again = document.querySelector('main > div');
  if (again && keep) again.scrollTop = keep;
}

// ------------------------------------------------------------ clicks
document.addEventListener('click', (e) => {
  const el = e.target.closest('[data-act]');
  if (!el || el.disabled) return;
  e.preventDefault();
  const act = el.dataset.act, arg = el.dataset.arg;
  if (act === 'toggle') {
    const cur = PAGE === 'setup' ? (S.mac.settings || {})[arg] : S.settings[arg];
    post({ act: 'toggle', key: arg, on: !cur });
  } else if (act === 'memory') post({ act: 'memory', gb: Number(arg) });
  else if (act === 'cpus') post({ act: 'cpus', n: Number(arg) });
  else if (act === 'page') { S.page = arg; render(); post({ act: 'page', page: arg }); }
  else if (act.startsWith('folderMode:')) post({ act: 'folderMode', path: act.slice(11), readOnly: arg === 'read' });
  else if (act === 'unshare') post({ act: 'unshare', path: arg });
  else if (act === 'look') { S.theme = arg; render(); post({ act: 'look', name: arg }); }
  else if (act === 'settings') post({ act: 'settings', page: arg });
  else post({ act, arg });
});

// While downloading, the screenshots turn every seven seconds
setInterval(() => {
  if (PAGE === 'setup' && S.step === 'downloading' && !reducedMotion()) { slide++; render(); }
}, 7000);

render();
