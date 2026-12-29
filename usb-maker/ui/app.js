// Zirah USB Maker's window, driven by the Rust engine (usb-maker/core)
// through Tauri. The window is dressed as Zirah itself: the look's own
// wallpaper, its glass (or bevels), its buttons and fonts, so people see
// what they are about to start.
'use strict';

// ---------------------------------------------------------------- backend
const T = window.__TAURI__;
const api = T
  ? {
      invoke: (cmd, args) => T.core.invoke(cmd, args),
      listen: (name, cb) => T.event.listen(name, (e) => cb(e.payload)),
      chooseFile: () => T.dialog.open({ multiple: false, directory: false, title: 'Choose a Zirah image or an ISO', filters: [{ name: 'Disk images and ISOs', extensions: ['raw', 'img', 'iso', 'zst', 'xz'] }] }),
      win: T.window.getCurrentWindow()
    }
  : window.ZirahMock;

// ---------------------------------------------------------------- state
const S = {
  info: { computer: 'macOS', theme: 'Frosted', version: '', releases: false, autotest: null },
  step: 'Image',
  image: null,
  imageError: null,
  checking: false,
  disks: [],
  sel: null,
  allowLarge: false,
  typed: '',
  stage: null,
  progress: { done: 0, total: 0, rate: 0 },
  summary: null,
  failure: null,
  notice: null,
  writing: false,
  stopAsk: false,
  dragOver: false,
  slide: 0,
  slideHeldUntil: 0,
  // The newest Zirah release to download (null: none, or not looked up yet)
  dl: null,
  dlArch: 'x86-64',
  // Looking up releases: 'idle', 'looking', 'none' (none published), 'failed'
  dlLook: 'idle',
  dlLookFail: null,
  downloading: false,
  // The download was deleted from the Done screen
  dlDeleted: false
};

// ---------------------------------------------------------------- helpers
const esc = (v) => String(v ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);

function fmtSize(bytes) {
  const gb = bytes / 1e9;
  if (gb >= 1000) return (gb / 1000).toFixed(1) + ' TB';
  if (gb >= 10) return Math.round(gb) + ' GB';
  if (gb >= 1) return gb.toFixed(1) + ' GB';
  return Math.round(bytes / 1e6) + ' MB';
}

const DAYS = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
function fmtDate(secs) {
  const d = new Date(secs * 1000);
  const hm = String(d.getHours()).padStart(2, '0') + ':' + String(d.getMinutes()).padStart(2, '0');
  return `${DAYS[d.getDay()]} ${d.getDate()} ${MONTHS[d.getMonth()]} ${d.getFullYear()} at ${hm}`;
}
function fmtAgo(secs) {
  const s = Math.max(0, Date.now() / 1000 - secs);
  if (s < 90) return 'just now';
  if (s < 5400) return Math.round(s / 60) + ' minutes ago';
  if (s < 129600) return Math.round(s / 3600) + ' hours ago';
  return Math.round(s / 86400) + ' days ago';
}
function fmtLeft(bytesLeft, rate) {
  if (!rate) return 'working out the time left';
  const sec = bytesLeft / rate;
  if (sec >= 90) return 'about ' + Math.round(sec / 60) + ' minutes left';
  if (sec >= 50) return 'about a minute left';
  return 'about ' + Math.max(5, Math.round(sec / 5) * 5) + ' seconds left';
}
const fmtRate = (r) => (r >= 1e6 ? Math.round(r / 1e6) + ' MB/s' : Math.round(r / 1e3) + ' kB/s');
const sha = (h) => (h ? h.match(/.{8}/g).slice(0, 2).join(' ') + ' … ' + h.match(/.{8}/g).slice(-2).join(' ') : '');
// The smallest usual stick size that holds the image (sticks hold a bit
// less than their label says).
function stickFor(bytes) {
  for (const n of [1, 2, 4, 8, 16, 32, 64, 128, 256]) if (n * 0.93e9 >= bytes) return n + ' GB';
  return fmtSize(bytes);
}
const LARGE = 300e9;
const normName = (s) => String(s || '').trim().toLowerCase().replace(/^\/dev\//, '').replace(/\s+/g, '');
function announce(text) {
  const el = document.getElementById('announce');
  if (el) el.textContent = text;
}
const reducedMotion = () => window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;

// ---------------------------------------------------------------- looks
const THEMES = zirahThemes();
const LOOK_NAMES = ['Frosted', 'Glass', 'Gel', 'Unix Classic', 'Gray Classic', 'Mono'];
// Each look's desktop as Zirah shows it before you choose a picture
// (branding/wallpapers/index.json "defaults", src/ui/Wallpaper.qml): a photo
// in Frosted, Glass and Gel, the look's own diagonal pinstripes in the two
// classic looks (3 and 4 px bands), and a 4 px checker in Mono.
// (base64, so it can sit inside a style="…" attribute)
const CHECKER = 'url(data:image/svg+xml;base64,PHN2ZyB4bWxucz0naHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmcnIHdpZHRoPSc4JyBoZWlnaHQ9JzgnIHNoYXBlLXJlbmRlcmluZz0nY3Jpc3BFZGdlcyc+PHJlY3Qgd2lkdGg9JzgnIGhlaWdodD0nOCcgZmlsbD0nI0ZGRkZGRicvPjxwYXRoIGQ9J00wIDBoNHY0SDB6TTQgNGg0djRINHonIGZpbGw9JyMwMDAwMDAnLz48L3N2Zz4=) 0 0 / 8px 8px repeat';
const pinstripes = (a, b, band) =>
  `repeating-linear-gradient(45deg, ${a} 0, ${a} ${band}px, ${b} ${band}px, ${b} ${2 * band}px)`;
const WALLS = {
  Frosted: 'url(look/wall-frosted.jpg) center / cover no-repeat',
  Glass: 'url(look/wall-glass.jpg) center / cover no-repeat',
  Gel: 'url(look/wall-gel.jpg) center / cover no-repeat',
  'Unix Classic': pinstripes('#4E7480', '#4A6F7B', 3),
  'Gray Classic': pinstripes('#7B80C9', '#7277C0', 4),
  Mono: CHECKER
};
// Short names for the pictures in look/ (look-*.jpg: Control Panel in each
// look, for the swatches)
const LOOK_KEY = { Frosted: 'frosted', Glass: 'glass', Gel: 'gel', 'Unix Classic': 'unix', 'Gray Classic': 'gray', Mono: 'mono' };
// "What you get" starts with the chosen look: its desktop and dock where the
// desktop is a photo, Files where it's a pattern (which alone says little)
const FIRST_LOOK = {
  Frosted: ['look/desk-frosted.jpg', 'The desktop'], Glass: ['look/desk-glass.jpg', 'The desktop'], Gel: ['look/desk-gel.jpg', 'The desktop'],
  'Unix Classic': ['look/files-unix.jpg', 'Files'], 'Gray Classic': ['look/files-gray.jpg', 'Files'], Mono: ['look/files-mono.jpg', 'Files']
};
function rgba(hex, a) {
  const h = String(hex).replace('#', '');
  if (h.length !== 6) return hex;
  const n = parseInt(h, 16);
  return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${a})`;
}

function tokens(name) {
  if (!THEMES[name]) name = 'Frosted';
  const t = THEMES[name];
  const frosted = name === 'Frosted', glass = name === 'Glass', gel = name === 'Gel';
  const unix = name === 'Unix Classic', gray = name === 'Gray Classic', mono = name === 'Mono';
  const classic = unix || gray;
  const dark = glass;
  const square = (t.winRadius ?? 0) === 0;
  const hard = unix ? '#2A2D38' : '#000000';
  const bevel = 'inset 2px 2px 0 #E6E8EE, inset -2px -2px 0 #5E6373';
  const ridge = 'inset 1px 1px 0 #FFFFFF, inset -1px -1px 0 #888888';
  const accent = mono ? '#000000' : t.accent;
  const text = dark ? '#FFFFFF' : t.cText;
  const muted = dark ? 'rgba(255,255,255,0.74)' : t.cMuted;
  const okC = dark ? '#4ADE80' : t.okDot;
  const c = {
    dark, square, classic, mono, glassy: frosted || glass,
    r: square ? 0 : 14, cr: square ? 0 : 10, ir: square ? 0 : 8, fr: square ? 0 : 7, chipR: square ? 0 : 6,
    dotR: square && !mono ? '0' : '50%', tileR: square ? '0' : '11px',
    font: t.font, monoFont: "'JetBrains Mono', ui-monospace, monospace",
    text, muted, faint: dark ? 'rgba(255,255,255,0.5)' : mono ? '#000000' : classic ? t.cMuted : 'rgba(15,23,42,0.42)',
    accent, ok: okC, danger: mono ? '#000000' : dark ? '#F87171' : t.danger,
    line: dark ? 'rgba(255,255,255,0.16)' : unix ? '#5E6373' : gray ? '#999999' : mono ? '#000000' : 'rgba(15,23,42,0.10)',
    blur: frosted || glass ? t.blur : 'none',

    // The window: the look's desktop under everything.
    wall: `${WALLS[name]}, ${t.wall}`,
    wallPixel: mono,
    titleBg: frosted ? 'rgba(255,255,255,0.56)' : glass ? t.barBg : t.toolBg,
    titleText: frosted ? '#0F172A' : glass ? '#FFFFFF' : t.toolText,
    titleBorder: frosted ? '1px solid rgba(255,255,255,0.55)' : glass ? t.barBorder : t.toolBorder,
    titleShadow: frosted ? '0 1px 0 rgba(15,23,42,0.06)' : glass ? t.barShadow : unix ? 'inset 0 1px 0 rgba(255,255,255,0.3)' : 'none',
    stripes: t.stripes,

    // The side panel and the sheet the screens sit on.
    railBg: frosted ? 'rgba(255,255,255,0.55)' : glass ? t.sideBg : gel ? 'linear-gradient(180deg, rgba(246,248,252,0.96) 0%, rgba(222,229,240,0.96) 100%)' : t.sideBg,
    railBorder: frosted ? '1px solid rgba(255,255,255,0.7)' : glass ? '1px solid rgba(255,255,255,0.3)' : gel ? '1px solid #A9B1BD' : '1px solid ' + hard,
    railShadow: frosted ? '0 12px 32px rgba(15,23,42,0.14)' : glass ? 'inset 0 1px 0 rgba(255,255,255,0.35), 0 18px 44px rgba(0,0,0,0.4)'
      : gel ? 'inset 0 1px 0 #FFFFFF, 0 10px 28px rgba(0,0,0,0.32)' : unix ? bevel + ', 3px 3px 0 rgba(0,0,0,0.3)' : gray ? ridge + ', 2px 2px 0 rgba(0,0,0,0.3)' : '2px 2px 0 #000000',
    railText: dark ? '#FFFFFF' : t.sideText, railMuted: dark ? 'rgba(255,255,255,0.76)' : t.sideMuted,
    sheetBg: frosted ? 'rgba(255,255,255,0.84)' : glass ? 'linear-gradient(180deg, rgba(255,255,255,0.13) 0%, rgba(255,255,255,0.04) 100%), rgba(11,24,46,0.66)' : gel ? '#FAFBFD' : t.cBg,
    sheetBorder: frosted ? '1px solid rgba(255,255,255,0.75)' : glass ? '1px solid rgba(255,255,255,0.34)' : gel ? '1px solid #A9B1BD' : '1px solid ' + hard,
    sheetShadow: frosted ? '0 18px 48px rgba(15,23,42,0.22), 0 2px 6px rgba(15,23,42,0.06)' : glass ? 'inset 0 1px 0 rgba(255,255,255,0.4), 0 24px 60px rgba(0,0,0,0.5)'
      : gel ? 'inset 0 1px 0 #FFFFFF, 0 16px 40px rgba(0,0,0,0.38)' : unix ? bevel + ', 3px 3px 0 rgba(0,0,0,0.3)' : gray ? ridge + ', 2px 2px 0 rgba(0,0,0,0.3)' : '2px 2px 0 #000000',

    // Inside the sheet.
    cardBg: frosted ? 'rgba(255,255,255,0.86)' : glass ? 'rgba(255,255,255,0.07)' : gel ? '#FFFFFF' : t.cardBg,
    cardBorder: frosted ? '1px solid rgba(15,23,42,0.08)' : glass ? '1px solid rgba(255,255,255,0.16)' : t.cardBorder,
    cardShadow: frosted ? '0 1px 2px rgba(15,23,42,0.05)' : gel ? '0 1px 2px rgba(0,0,0,0.08)' : unix ? 'inset 1px 1px 0 #E6E8EE, inset -1px -1px 0 #5E6373' : 'none',
    chipBg: dark ? 'rgba(255,255,255,0.12)' : mono ? '#FFFFFF' : unix ? '#B4B8C5' : gray ? '#E4E4E4' : 'rgba(15,23,42,0.06)',
    chipBorder: mono || classic ? '1px solid ' + hard : 'none',
    tileBg: dark ? 'rgba(96,165,250,0.18)' : mono ? '#FFFFFF' : unix ? '#B4B8C5' : gray ? '#DDDDDD' : rgba(accent, 0.11),
    tileInk: dark ? '#BFDBFE' : mono ? '#000000' : classic ? '#111111' : accent,
    tileBorder: mono || classic ? '1px solid ' + hard : dark ? '1px solid rgba(255,255,255,0.14)' : 'none',
    selTint: dark ? 'rgba(96,165,250,0.16)' : mono ? '#FFFFFF' : unix ? '#C9CEDB' : gray ? '#E6E6F7' : rgba(accent, 0.07),
    fieldBg: dark ? 'rgba(255,255,255,0.12)' : t.fieldBg, fieldText: dark ? '#FFFFFF' : t.fieldText,
    dropBorder: '2px dashed ' + (dark ? 'rgba(255,255,255,0.32)' : mono ? '#000000' : classic ? '#5E6373' : rgba(accent, 0.38)),
    dropBg: dark ? 'rgba(96,165,250,0.06)' : mono || classic ? 'transparent' : rgba(accent, 0.035),
    track: dark ? 'rgba(255,255,255,0.14)' : mono ? '#FFFFFF' : classic ? '#9EA3B2' : 'rgba(15,23,42,0.08)',
    trackBorder: mono ? '1px solid #000000' : classic ? '1px solid ' + hard : 'none',
    fill: mono ? 'repeating-linear-gradient(45deg, #000000 0 3px, #FFFFFF 3px 5px)' : classic ? accent
      : gel ? 'linear-gradient(180deg, #A8CCFF 0%, #4C8DF0 48%, #2A6BD8 52%, #5FA0F5 100%)'
      : glass ? 'linear-gradient(90deg, #38BDF8, #60A5FA 60%, #A5B4FC)' : 'linear-gradient(90deg, #3B82F6, #2563EB 60%, #4F46E5)',
    okTint: mono ? '#FFFFFF' : rgba(okC, dark ? 0.2 : 0.13), okRing: mono ? '2px solid #000000' : classic ? '1px solid ' + hard : 'none',
    warn: mono ? { bg: '#FFFFFF', border: '1px solid #000000', text: '#000000', icon: '#000000' }
      : dark ? { bg: 'rgba(251,191,36,0.12)', border: '1px solid rgba(251,191,36,0.42)', text: '#FDE68A', icon: '#FBBF24' }
      : unix ? { bg: '#D9CFA8', border: '1px solid #2A2D38', text: '#111111', icon: '#7A4E00' }
      : gray ? { bg: '#FFF6D5', border: '1px solid #000000', text: '#000000', icon: '#8A5A00' }
      : { bg: '#FFFBEB', border: '1px solid #FCD34D', text: '#78350F', icon: '#B45309' },
    dz: mono ? { bg: '#FFFFFF', border: '1px solid #000000', text: '#000000', icon: '#000000', soft: '#FFFFFF' }
      : dark ? { bg: 'rgba(239,68,68,0.13)', border: '1px solid rgba(248,113,113,0.42)', text: '#FECACA', icon: '#F87171', soft: 'rgba(239,68,68,0.2)' }
      : unix ? { bg: '#CDB9BE', border: '1px solid #2A2D38', text: '#111111', icon: '#9B2335', soft: '#CDB9BE' }
      : gray ? { bg: '#FFE9E9', border: '1px solid #000000', text: '#000000', icon: '#B00000', soft: '#FFE9E9' }
      : { bg: '#FEF2F2', border: '1px solid #FECACA', text: '#7F1D1D', icon: '#DC2626', soft: '#FEE2E2' },

    // Buttons, as the look draws them.
    btn: {
      primary: [t.pBg ?? accent, t.pText, t.pBorder, t.pShadow === 'none' && (frosted) ? '0 1px 2px rgba(37,99,235,0.35)' : t.pShadow, 600],
      secondary: [t.sBg, t.sText, t.sBorder, t.sShadow, 500],
      danger: mono ? ['#000000', '#FFFFFF', '2px solid #000000', '0 0 0 2px #FFFFFF, 0 0 0 3px #000000', 600]
        : gel ? ['linear-gradient(180deg, #FCA5A5 0%, #EF4444 48%, #DC2626 52%, #F87171 100%)', '#FFFFFF', '1px solid #B91C1C', '0 1px 2px rgba(0,0,0,0.35), inset 0 1px 0 rgba(255,255,255,0.5)', 600]
        : glass ? ['linear-gradient(180deg, #F87171 0%, #DC2626 50%, #B91C1C 51%, #991B1B 100%)', '#FFFFFF', '1px solid rgba(255,255,255,0.35)', 'inset 0 1px 0 rgba(255,255,255,0.4)', 600]
        : classic ? [t.danger, '#FFFFFF', '1px solid ' + hard, unix ? bevel.replace(/#E6E8EE/g, '#D88A96').replace(/#5E6373/g, '#5A1420') : '0 0 0 2px #E3E3E3, 0 0 0 3px #000000', 600]
        : ['#DC2626', '#FFFFFF', 'none', '0 1px 2px rgba(220,38,38,0.35)', 600],
      text: ['transparent', muted, 'none', 'none', 500]
    },
    pRadius: t.pRadius,
    wb: { size: t.wbSize, radius: t.wbRadius, bg: t.wbBg, border: t.wbBorder, glyph: t.wbGlyph, shadow: t.wbShadow },
    pop: { bg: dark ? '#14243D' : gel ? '#FAFBFD' : t.popSolid, border: t.popBorder, radius: t.popRadius, shadow: t.popShadow, ov: t.ovBg }
  };
  const mark = mono ? { metal: false, ink: '#000000', accent: '#000000' }
    : classic ? { metal: false, ink: '#2A2D38', accent: '#5D6F99' }
    : { metal: true };
  return { t, c, mark, name };
}

// ---------------------------------------------------------------- icons
const ICON = {
  download: 'M12 4v11 M7 10l5 5l5-5 M5 20h14',
  upload: 'M12 15V4 M7 9l5-5l5 5 M5 20h14',
  file: 'M14 3H7a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V8z M14 3v5h5 M9 13h6 M9 17h4',
  stick: 'M7 11h10v9a2 2 0 0 1-2 2H9a2 2 0 0 1-2-2z M9 11V4h6v7 M11 6.5v1.5 M13 6.5v1.5',
  card: 'M7 3h7l4 4v13a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V4a1 1 0 0 1 1-1z M10 3v3 M12.5 3v3',
  drive: 'M4 7a2 2 0 0 1 2-2h12a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2z M4 13h16 M16.5 16h.5',
  check: 'M5 12l5 5L20 7',
  warn: 'M12 3l9.5 17h-19z M12 10v4 M12 17.5v.5',
  stop: 'M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8v5 M12 16v.5',
  folder: 'M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z',
  shield: 'M12 3l8 3v6c0 4.5-3.4 8.3-8 9c-4.6-.7-8-4.5-8-9V6z M9.5 12l2 2l3.5-3.5',
  lock: 'M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3',
  power: 'M12 3v8 M6.3 7.2a8 8 0 1 0 11.4 0',
  menu: 'M4 6h16 M4 12h16 M4 18h10',
  monitor: 'M3 5h18v11H3z M8 20h8 M12 16v4',
  arrow: 'M4 12h15 M13 6l6 6l-6 6',
  close: 'M6 6l12 12 M18 6L6 18',
  minimize: 'M5 12h14',
  disc: 'M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 9.5a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z M6.8 9.2a6 6 0 0 1 2.4-2.4'
};
const svg = (d, size, color, width = 2, extra = '') =>
  `<svg width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="${color}" stroke-width="${width}" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" ${extra}><path d="${d}"/></svg>`;
const spinner = (size, color, width = 2.6) =>
  `<svg class="fxspin" width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="${color}" stroke-width="${width}" stroke-linecap="round" aria-hidden="true"><path d="M12 3a9 9 0 1 1-9 9"/></svg>`;

let markSeq = 0;
function mark(k, size) {
  // Zirah's mark (0.9.7): F, the crest (the round steel shield with the helmet
  // in front) from 60 px, E, the shield, from 40 px, and the shield made for
  // small sizes below that; flat looks draw the shield in two colours (as
  // branding/mark.py and src/ui/Mark.qml draw them)
  if (k.mark.metal) {
    const file = size >= 60 ? 'crest.svg' : size >= 40 ? 'mark-metal.svg' : 'mark-small.svg';
    return `<img src="${file}" width="${size}" height="${size}" alt="" aria-hidden="true" style="display:block;flex-shrink:0;filter:drop-shadow(0 ${Math.round(size / 24)}px ${Math.round(size / 10)}px rgba(15,23,42,0.28));">`;
  }
  const id = 'fxm' + ++markSeq;
  const ring = size < 26 ? 11 : size < 50 ? 9.5 : 8;
  const field = 48 - ring - (size < 26 ? 5 : 6), tip = field - 3, half = size < 26 ? 6.5 : 5.4;
  const f = (n) => n.toFixed(2);
  let rays = '';
  for (let r = 0; r < 8; r++) {
    const a = r * Math.PI / 4, c = Math.cos(a), s = Math.sin(a), t = r % 2 ? tip * 0.855 : tip;  // the diagonals shorter
    rays += `M${f(50 + t * s)} ${f(50 - t * c)} L${f(50 + half * c)} ${f(50 + half * s)} L${f(50 - half * c)} ${f(50 - half * s)} Z `;
  }
  return `<svg width="${size}" height="${size}" viewBox="0 0 100 100" aria-hidden="true" style="flex-shrink:0"><defs><mask id="${id}" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100"><rect x="0" y="0" width="100" height="100" fill="#FFFFFF"/><path d="${rays}" fill="#000000"/><circle cx="50" cy="50" r="10" fill="#000000"/></mask></defs><circle cx="50" cy="50" r="${48 - ring / 2}" fill="none" stroke="${k.mark.ink}" stroke-width="${ring}"/><circle cx="50" cy="50" r="${field}" fill="${k.mark.accent}" mask="url(#${id})"/><circle cx="50" cy="50" r="${size < 26 ? 7 : 5.5}" fill="${k.mark.ink}"/></svg>`;
}

// A USB stick with Zirah's shield on it.
function stickArt(k, height, plugged = false) {
  const { c } = k;
  const id = 'st' + ++markSeq;
  const flat = c.classic || c.mono;
  const body = c.mono ? '#FFFFFF' : c.classic ? (k.name === 'Unix Classic' ? '#5D6F99' : '#4A4AC4') : `url(#${id}b)`;
  const edge = c.mono || c.classic ? (k.name === 'Unix Classic' ? '#2A2D38' : '#000000') : 'rgba(10,20,45,0.55)';
  const metal = flat ? (c.mono ? '#FFFFFF' : '#C8CCD6') : `url(#${id}m)`;
  const w = Math.round(height * 0.56);
  return `<svg width="${w}" height="${height}" viewBox="0 0 56 100" aria-hidden="true" ${plugged ? 'class="fxplug"' : ''}>
    <defs>
      <linearGradient id="${id}b" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#5B8DEF"/><stop offset="0.45" stop-color="#2F6FE8"/><stop offset="1" stop-color="#172E6E"/></linearGradient>
      <linearGradient id="${id}m" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#9AA5B5"/><stop offset="0.35" stop-color="#E7ECF3"/><stop offset="0.7" stop-color="#A9B3C2"/><stop offset="1" stop-color="#6D7989"/></linearGradient>
      <linearGradient id="${id}g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#FFFFFF" stop-opacity="0.45"/><stop offset="0.5" stop-color="#FFFFFF" stop-opacity="0.08"/><stop offset="1" stop-color="#FFFFFF" stop-opacity="0"/></linearGradient>
    </defs>
    <rect x="15" y="2" width="26" height="26" rx="${flat ? 0 : 2.5}" fill="${metal}" stroke="${edge}" stroke-width="1"/>
    <rect x="21" y="9" width="5" height="5" fill="${edge}" opacity="0.55"/><rect x="30" y="9" width="5" height="5" fill="${edge}" opacity="0.55"/>
    <rect x="6" y="26" width="44" height="72" rx="${flat ? 0 : 9}" fill="${body}" stroke="${edge}" stroke-width="${flat ? 1.5 : 1}"/>
    ${flat ? '' : `<rect x="7" y="27" width="42" height="34" rx="8" fill="url(#${id}g)"/>`}
    <g transform="translate(14 46) scale(0.28)">
      <path d="M50 5 L87 15.5 V46 C87 70.5 70.5 86.5 50 96 C29.5 86.5 13 70.5 13 46 V15.5 Z" fill="none" stroke="${c.mono ? '#000000' : '#FFFFFF'}" stroke-opacity="${c.mono ? 1 : 0.92}" stroke-width="10" stroke-linejoin="round"/>
      <circle cx="50" cy="49" r="17" fill="${c.mono ? '#000000' : '#FFFFFF'}" fill-opacity="${c.mono ? 1 : 0.92}"/>
    </g>
  </svg>`;
}

// ---------------------------------------------------------------- pieces
function button(k, label, act, kind = 'secondary', opts = {}) {
  const { c } = k;
  const s = c.btn[kind];
  const off = !!opts.disabled;
  return `<button type="button" data-act="${act}" ${opts.arg != null ? `data-arg="${esc(opts.arg)}"` : ''} ${opts.id ? `id="${opts.id}"` : ''} ${off ? 'disabled' : ''} class="btn" style="height:${opts.small ? 28 : 34}px;padding:0 ${opts.small ? 12 : 18}px;border:${s[2]};border-radius:${c.pRadius}px;background:${s[0]};color:${s[1]};box-shadow:${off ? 'none' : s[3]};opacity:${off ? 0.45 : 1};font-size:${opts.small ? 12 : 13}px;font-weight:${s[4]};white-space:nowrap;${opts.style || ''}">${opts.icon ? svg(opts.icon, 15, 'currentColor', 2.2, 'style="margin-right:7px;vertical-align:-3px"') : ''}${esc(label)}</button>`;
}

const card = (k, inner, style = '', label = '') =>
  `<section ${label ? `aria-label="${esc(label)}"` : ''} style="border-radius:${k.c.cr}px;background:${k.c.cardBg};border:${k.c.cardBorder};box-shadow:${k.c.cardShadow};${style}">${inner}</section>`;

const tile = (k, icon, size, glyph) =>
  `<span aria-hidden="true" style="width:${size}px;height:${size}px;flex-shrink:0;box-sizing:border-box;border-radius:${k.c.tileR};background:${k.c.tileBg};border:${k.c.tileBorder};color:${k.c.tileInk};display:flex;align-items:center;justify-content:center;">${svg(icon, glyph, 'currentColor', 1.8)}</span>`;

// A Zirah disk image: the mark on a tile. Another system's ISO: a disc;
// any other disk image: a file.
function imageTile(k, size, img) {
  const { c } = k;
  const bg = c.dark ? 'linear-gradient(160deg, rgba(255,255,255,0.18), rgba(255,255,255,0.05))'
    : c.mono ? '#FFFFFF' : c.classic ? '#DDDDDD' : 'linear-gradient(160deg, #FFFFFF 0%, #E8EEF8 100%)';
  const border = c.mono || c.classic ? '1px solid #000000' : c.dark ? '1px solid rgba(255,255,255,0.22)' : '1px solid rgba(15,23,42,0.08)';
  const shadow = c.mono || c.classic ? 'none' : c.dark ? 'inset 0 1px 0 rgba(255,255,255,0.25)' : '0 1px 2px rgba(15,23,42,0.08), 0 6px 16px rgba(37,99,235,0.10)';
  return `<span aria-hidden="true" style="width:${size}px;height:${size}px;flex-shrink:0;box-sizing:border-box;border-radius:${c.square ? 0 : Math.round(size / 4.5)}px;background:${bg};border:${border};box-shadow:${shadow};display:flex;align-items:center;justify-content:center;color:${c.tileInk};">${kindOf(img) === 'zirah' ? mark(k, Math.round(size * 0.66)) : svg(kindOf(img) === 'iso' ? ICON.disc : ICON.file, Math.round(size * 0.5), 'currentColor', 1.8)}</span>`;
}

// What goes on the stick: Zirah, another system's ISO, or some other disk
// image. The words on every screen after the image follow it.
// A Zirah .iso is Zirah: its start-up steps, Secure Boot card and slideshow.
const kindOf = (img) => (!img ? 'zirah' : img.zirah ? 'zirah' : img.iso ? 'iso' : 'other');
// A release's image goes by its name ("Zirah 0.9 Beta").
const what = (img, capital) => (img && img.listed && img.listed.name) || ({ zirah: 'Zirah', iso: 'the ISO', other: 'the image' })[kindOf(img)].replace(/^t/, capital ? 'T' : 't');
// What a beta or release candidate says about itself, as the installer does.
const stageNote = (stage, short) => stage === 'beta'
  ? (short ? 'A beta: things may still change or break.' : 'This is a beta of Zirah: things may still change or break, so keep a copy of anything important.')
  : stage === 'rc' ? (short ? 'A release candidate: nearly finished.' : 'This is a release candidate of Zirah: nearly finished, but things may still change.') : '';

function banner(k, kind, title, text) {
  const z = kind === 'danger' ? k.c.dz : k.c.warn;
  return `<div role="${kind === 'danger' ? 'alert' : 'note'}" style="display:flex;gap:12px;align-items:flex-start;padding:12px 14px;border-radius:${k.c.ir}px;background:${z.bg};border:${z.border};color:${z.text};flex-shrink:0;">
    ${svg(kind === 'danger' ? ICON.stop : ICON.warn, 20, z.icon, 2, 'style="flex-shrink:0"')}
    <span style="display:flex;flex-direction:column;gap:3px;line-height:1.45;"><span style="font-weight:600;">${esc(title)}</span>${text ? `<span>${esc(text)}</span>` : ''}</span>
  </div>`;
}

const chip = (k, text, style = '') =>
  `<span style="display:inline-flex;align-items:center;gap:6px;height:24px;padding:0 9px;box-sizing:border-box;border-radius:${k.c.chipR}px;background:${k.c.chipBg};border:${k.c.chipBorder};font-size:12px;white-space:nowrap;${style}">${text}</span>`;
const kbd = (k, key) =>
  `<kbd style="display:inline-flex;align-items:center;justify-content:center;min-width:26px;height:22px;padding:0 6px;box-sizing:border-box;border-radius:${k.c.square ? 0 : 5}px;background:${k.c.dark ? 'rgba(255,255,255,0.14)' : k.c.mono ? '#FFFFFF' : '#FFFFFF'};border:1px solid ${k.c.dark ? 'rgba(255,255,255,0.3)' : k.c.mono || k.c.classic ? '#000000' : 'rgba(15,23,42,0.18)'};box-shadow:${k.c.mono || k.c.classic ? 'none' : `0 2px 0 ${k.c.dark ? 'rgba(0,0,0,0.35)' : 'rgba(15,23,42,0.14)'}`};font-family:${k.c.monoFont};font-size:11.5px;font-weight:500;color:${k.c.text};">${esc(key)}</kbd>`;

// Two or more choices in one pill: the chosen one filled
function segmented(k, items, value, act) {
  const { c } = k;
  const r = c.square ? 0 : 8;
  return `<span role="radiogroup" style="display:inline-flex;padding:3px;gap:3px;border-radius:${r + 3}px;background:${c.chipBg};border:${c.chipBorder};">${items.map(([v, label]) => {
    const on = v === value;
    return `<button type="button" role="radio" aria-checked="${on}" data-act="${act}" data-arg="${esc(v)}" style="height:28px;padding:0 12px;border-radius:${r}px;border:${on && (c.mono || c.classic) ? '1px solid #000000' : 'none'};background:${on ? (c.mono ? '#000000' : c.dark ? 'rgba(255,255,255,0.16)' : '#FFFFFF') : 'transparent'};color:${on && c.mono ? '#FFFFFF' : on ? c.text : c.muted};font-weight:${on ? 600 : 500};font-size:12.5px;box-shadow:${on && !c.mono && !c.classic && !c.dark ? '0 1px 2px rgba(15,23,42,0.14), 0 0 0 1px rgba(15,23,42,0.05)' : 'none'};white-space:nowrap;">${esc(label)}</button>`;
  }).join('')}</span>`;
}

function title(k, text, lead = '') {
  return `<div style="display:flex;flex-direction:column;gap:5px;flex-shrink:0;">
    <h2 style="font-size:22px;line-height:1.2;font-weight:600;letter-spacing:${k.c.mono ? 0 : '-0.012em'};">${esc(text)}</h2>
    ${lead ? `<p style="margin:0;color:${k.c.muted};line-height:1.5;">${esc(lead)}</p>` : ''}
  </div>`;
}
const muted = (k, text, style = '') => `<span style="color:${k.c.muted};${style}">${esc(text)}</span>`;

// ---------------------------------------------------------------- per-system words
function sys() {
  return {
    Windows: {
      perm: 'Windows asks whether to let Zirah USB Maker make changes to this device. Choose Yes.',
      next: 'Next, Windows asks whether to let Zirah USB Maker make changes.'
    },
    macOS: {
      perm: 'macOS asks for an administrator’s name and password in its own window.',
      next: 'Next, macOS asks for an administrator’s password.'
    },
    Linux: {
      perm: 'Your system asks for an administrator’s password. On Zirah it’s Zirah’s own password card.',
      next: 'Next, your system asks for an administrator’s password.'
    }
  }[S.info.computer] || { perm: 'Your computer asks for permission.', next: 'Next, your computer asks for permission.' };
}

// ---------------------------------------------------------------- disks
function volumeName(v) {
  const letter = S.info.computer === 'Windows' && v.mount ? ` (${v.mount.replace(/\\$/, '')})` : '';
  return (v.label || 'Untitled') + letter;
}
function volumeLine(v) {
  const parts = [volumeName(v)];
  if (v.fs) parts.push(v.fs);
  if (v.used != null) parts.push(fmtSize(v.used) + ' of files');
  return parts.join(' · ');
}
function nowOnIt(d) {
  if (!d.volumes.length) return 'Nothing readable on it';
  const first = volumeLine(d.volumes[0]);
  return d.volumes.length > 1 ? `${first} + ${d.volumes.length - 1} more` : first;
}
// The least a stick must hold: the image, and for a sealed Zirah also the
// data partition its first start makes on the stick (core's stick_need).
const stickNeed = (img) => (img ? Math.max(img.stickNeed || 0, img.size) : 0);
function assess(d) {
  const need = stickNeed(S.image);
  if (need && d.size < need) {
    return { ok: false, why: need > S.image.size ? `Too small: Zirah needs ${fmtSize(need)} on the stick` : `Too small: the image needs ${fmtSize(need)}` };
  }
  if (d.size > LARGE && !S.allowLarge) return { ok: false, why: 'Over 300 GB, so probably not a USB stick' };
  if (d.size > LARGE) return { ok: true, why: 'Large disk: make sure it’s the one you mean' };
  return { ok: true, why: nowOnIt(d) };
}
const chosen = () => S.disks.find((d) => d.id === S.sel) || null;

// ---------------------------------------------------------------- a look at Zirah
// Real screenshots of Zirah, taken on the 0.9.7 development image as "Alex"
// (look/CREDITS.md), shown while the stick is written. A fourth item is where
// the picture is pinned when the box cuts it (CSS object-position), for a
// slide whose words point at a corner.
const SLIDES = [
  ['look/shot-hello.jpg', 'A desktop that says hello', 'The first time you sign in, the professor offers a one-minute tour. After that he waits in the top bar and in Help.'],
  ['look/shot-apps.jpg', 'Every app, one click away', 'The shield in the top-left corner opens every app, setting and file. Or just start typing.', '0% 0%'],
  ['look/shot-looks.jpg', 'Six looks', 'Frosted, Glass, Gel, Unix Classic, Gray Classic and Mono, each with your choice of colour and a dark version. Try them on the left.'],
  ['look/shot-online.jpg', 'Asks before going online', 'A program that wants to reach the internet waits for your answer, and Zirah remembers it.'],
  ['look/shot-network.jpg', 'Sees every connection', 'Network Monitor shows which apps talk to which countries, now, today and this month.'],
  ['look/shot-files.jpg', 'Files that explain themselves', 'What a folder holds, how big it is and how much space is left, at a glance. With tabs, Quick Look and undo.'],
  ['look/shot-office.jpg', 'Documents, sheets and slides', 'Zirah Office opens them safely: files from strangers open read-only, and macros never run.'],
  ['look/shot-whiteboard.jpg', 'Sketch, or draw from text', 'Whiteboard turns a few lines of text into a diagram, and keeps the two in step as you change either.'],
  ['look/shot-lockers.jpg', 'Apps from any Linux', 'Lockers makes an Ubuntu, Fedora, Debian or Arch box whose apps open on your desktop, walled off from your files.'],
  ['look/shot-calendar.jpg', 'Your week at a glance', 'Calendar shares accounts with Mail and Contacts, and fills in birthdays and holidays by itself.'],
  ['look/shot-weather.jpg', 'Weather that doesn’t track you', 'You choose the town. Zirah never guesses where you are from your internet address.'],
  ['look/shot-pictures.jpg', 'Your pictures, big', 'Zirah Pictures opens photos with a filmstrip of the rest, and Edit is one click away.'],
  ['look/shot-passwords.jpg', 'Passwords stay with you', 'Kept on this computer, and shown only after your login password.'],
  ['look/shot-doctor.jpg', 'A check-up when you want one', 'Zirah Doctor looks at speed, space, updates, safety and more, then shows only what’s worth a look, each with one plain fix.'],
  ['look/shot-help.jpg', 'Help in plain words', 'Say what you want to do, or press F1 in any app to open the page about it.']
];
const slideOf = (src) => SLIDES.find((s) => s[0] === src);

function showcase(k) {
  const { c } = k;
  const i = S.slide % SLIDES.length;
  const imgs = SLIDES.map(([src, alt, , pin], n) =>
    `<img class="slide" data-n="${n}" src="${src}" alt="${n === i ? esc(alt) : ''}" style="position:absolute;top:0;right:0;bottom:0;left:0;width:100%;height:100%;object-fit:cover;object-position:${pin || '50% 30%'};opacity:${n === i ? 1 : 0};transition:opacity 0.9s ease;${c.mono ? 'filter:grayscale(1) contrast(1.15);' : ''}">`).join('');
  const dots = SLIDES.map((s, n) =>
    `<button type="button" data-act="slide" data-arg="${n}" aria-label="${esc(s[1])}" aria-current="${n === i}" class="dot" style="width:${n === i ? 18 : 7}px;height:7px;padding:0;border:none;border-radius:${c.square ? 0 : 4}px;background:${n === i ? '#FFFFFF' : 'rgba(255,255,255,0.5)'};transition:width 0.3s ease;"></button>`).join('');
  return `<figure id="show" aria-label="A look at Zirah" style="position:relative;margin:0;flex:1 1 auto;min-height:150px;border-radius:${c.cr}px;overflow:hidden;background:#0B1220;border:${c.mono || c.classic ? '1px solid #000000' : 'none'};box-shadow:${c.mono || c.classic ? 'none' : c.dark ? '0 0 0 1px rgba(255,255,255,0.2), 0 12px 30px rgba(0,0,0,0.4)' : '0 0 0 1px rgba(15,23,42,0.08), 0 12px 30px rgba(15,23,42,0.18)'};">
    ${imgs}
    <figcaption style="position:absolute;left:0;right:0;bottom:0;padding:46px 18px 14px;display:flex;align-items:flex-end;gap:16px;background:linear-gradient(180deg, rgba(2,6,23,0) 0%, rgba(2,6,23,0.55) 45%, rgba(2,6,23,0.82) 100%);color:#FFFFFF;">
      <span style="flex:1;display:flex;flex-direction:column;gap:3px;min-width:0;">
        <span style="font-size:10.5px;font-weight:600;letter-spacing:0.08em;text-transform:uppercase;opacity:0.75;">While you wait · ${S.step === 'Downloading' || kindOf(S.image) === 'zirah' ? 'Zirah' : 'Meet Zirah'}</span>
        <span id="slide-title" style="font-size:16px;font-weight:600;">${esc(SLIDES[i][1])}</span>
        <span id="slide-text" style="font-size:12.5px;line-height:1.45;opacity:0.92;">${esc(SLIDES[i][2])}</span>
      </span>
      <span id="dots" style="display:flex;gap:5px;align-items:center;padding-bottom:5px;">${dots}</span>
    </figcaption>
  </figure>`;
}
function showSlide(n) {
  S.slide = (n + SLIDES.length) % SLIDES.length;
  const fig = document.getElementById('show');
  if (!fig) return;
  fig.querySelectorAll('img.slide').forEach((img) => {
    const on = Number(img.dataset.n) === S.slide;
    img.style.opacity = on ? 1 : 0;
    img.alt = on ? SLIDES[S.slide][1] : '';
  });
  document.getElementById('slide-title').textContent = SLIDES[S.slide][1];
  document.getElementById('slide-text').textContent = SLIDES[S.slide][2];
  document.getElementById('dots').innerHTML = SLIDES.map((s, m) =>
    `<button type="button" data-act="slide" data-arg="${m}" aria-label="${esc(s[1])}" aria-current="${m === S.slide}" class="dot" style="width:${m === S.slide ? 18 : 7}px;height:7px;padding:0;border:none;border-radius:${tokens(S.info.theme).c.square ? 0 : 4}px;background:${m === S.slide ? '#FFFFFF' : 'rgba(255,255,255,0.5)'};transition:width 0.3s ease;"></button>`).join('');
}

// ---------------------------------------------------------------- screens
function screenImage(k) {
  const { c } = k;
  const dl = !S.info.releases
    ? { text: 'No release is published yet. When there is one, it’s downloaded here and checked against Zirah’s signature.', label: 'Download', act: 'dlLook', off: true }
    : S.dlLook === 'failed'
      ? S.dlLookFail && S.dlLookFail.code === 'notSigned'
        ? { text: 'The newest release didn’t pass the check of Zirah’s two signatures, so it isn’t offered.', label: 'Try again', act: 'dlLook', off: false }
        : { text: `Zirah’s releases couldn’t be reached${S.dlLookFail ? ` (${S.dlLookFail.detail || S.dlLookFail.message})` : ''}. Check the internet connection.`, label: 'Try again', act: 'dlLook', off: false }
      : S.dlLook === 'none'
        ? { text: 'No release is published yet. When there is one, it’s downloaded here and checked against Zirah’s signature.', label: 'Download', act: 'dlLook', off: true }
        : { text: 'Looking for the newest Zirah…', label: 'Download', act: 'dlLook', off: true };
  const R = S.dl;
  const sizes = R && R.sizes[S.dlArch];
  const archName = S.dlArch === 'arm64' ? 'ARM computers' : '64-bit PCs';
  // Where it comes from, when that isn't Zirah's releases on GitHub.
  const fromNote = sizes && sizes.from && sizes.from.why !== 'release' ? ` ${esc(sizes.from.words)}.` : '';
  const dlCard = !R ? null : R.state === 'resume'
    ? card(k, `${tile(k, ICON.download, 38, 20)}
      <span style="display:flex;flex-direction:column;gap:5px;flex:1;min-width:0;">
        <span style="font-weight:600;">Continue downloading ${esc(R.name)}</span>
        <span style="font-size:12px;line-height:1.45;color:${c.muted};">${fmtSize(R.done)} of ${fmtSize(R.total)} is already in Downloads › Zirah (for ${archName}). It carries on from there.</span>
        <span style="display:flex;align-items:center;gap:8px;margin-top:3px;"><span style="flex:1;height:6px;border-radius:3px;background:${c.track};overflow:hidden;"><span style="display:block;height:100%;width:${Math.round(R.done / R.total * 100)}%;background:${c.fill};"></span></span><span style="font-size:11.5px;color:${c.muted};font-variant-numeric:tabular-nums;">${Math.round(R.done / R.total * 100)}%</span></span>
      </span>
      <span style="display:flex;flex-direction:column;gap:6px;flex-shrink:0;">${button(k, 'Continue', 'dlStart', 'primary', { small: true })}${button(k, 'Delete it', 'dlDelete', 'text', { small: true })}</span>`, 'display:flex;align-items:center;gap:14px;padding:12px 14px;flex-shrink:0;', 'Continue downloading Zirah')
    : card(k, `${tile(k, ICON.download, 38, 20)}
      <span style="display:flex;flex-direction:column;gap:3px;flex:1;min-width:0;">
        <span style="font-weight:600;">Download ${esc(R.name)} <span style="font-weight:400;color:${c.muted};">· built ${esc(fmtDate(R.built).replace(/ at .*/, ''))}</span></span>
        <span style="font-size:12px;line-height:1.45;color:${c.muted};">${R.relStage ? esc(stageNote(R.relStage, true)) + ' ' : ''}${sizes ? sizes.iso ? `An .iso of ${fmtSize(sizes.dl)}, written to the stick as it is. Checked against Zirah’s two signatures before it’s used.${fromNote}` : `${fmtSize(sizes.dl)} to download, ${fmtSize(sizes.raw)} on the stick. Checked against Zirah’s two signatures before it’s used.${fromNote}` : `This release has no image for ${archName} yet.`}</span>
        <span style="display:flex;align-items:center;gap:10px;margin-top:7px;">${segmented(k, [['x86-64', '64-bit PC (Intel, AMD)'], ['arm64', 'ARM computer']], S.dlArch, 'dlArch')}<span style="flex:1"></span>${button(k, 'Download', 'dlStart', 'primary', { small: true, disabled: !sizes })}</span>
      </span>`, 'display:flex;align-items:flex-start;gap:14px;padding:12px 14px;flex-shrink:0;', 'Download Zirah');
  const err = S.imageError ? banner(k, 'danger', S.imageError.message, S.imageError.detail || '') : '';
  return `
    ${title(k, 'Which Zirah goes on the stick?', 'Choose a Zirah image, or another system’s ISO. Nothing is erased until you confirm, two steps from now.')}
    <div class="drop ${S.dragOver ? 'over' : ''}" style="flex:1 1 auto;min-height:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:${err ? 6 : 10}px;box-sizing:border-box;padding:${err ? 12 : 18}px;border:${c.dropBorder};border-radius:${c.cr}px;background:${c.dropBg};text-align:center;">
      ${S.checking ? `<span style="height:76px;display:flex;align-items:center;">${spinner(40, c.accent)}</span>` : err ? '' : imageTile(k, 76)}
      <span style="font-size:16px;font-weight:600;margin-top:${err ? 0 : 4}px;">${S.checking ? 'Looking at the image…' : 'Drop a Zirah image or an ISO here'}</span>
      ${muted(k, '.raw, .img or .iso, also packed as .xz or .zst', 'font-size:12.5px')}
      ${err ? '' : '<span style="height:4px"></span>'}
      ${button(k, 'Choose file…', 'choose', 'primary', { disabled: S.checking })}
    </div>
    ${err}
    ${dlCard || card(k, `${tile(k, ICON.download, 38, 20)}
      <span style="display:flex;flex-direction:column;gap:2px;flex:1;min-width:0;">
        <span style="font-weight:600;">Download Zirah</span>
        <span style="font-size:12px;line-height:1.45;color:${c.muted};">${esc(dl.text)}</span>
      </span>
      ${button(k, dl.label, dl.act, 'secondary', { disabled: dl.off, style: 'flex-shrink:0' })}`, 'display:flex;align-items:center;gap:14px;padding:12px 14px;flex-shrink:0;', 'Download Zirah')}`;
}

function archLabel(img) {
  if (img.iso && !img.zirah) return img.iso.label ? `An ISO · ${img.iso.label}` : 'An ISO image';
  const name = img.listed ? img.listed.name : 'Zirah';
  if (img.arch === 'x86_64') return `${name} for 64-bit PCs with UEFI`;
  if (img.arch === 'arm64') return `${name} for 64-bit ARM computers with UEFI`;
  return 'Disk image';
}

function screenReady(k) {
  const { c } = k;
  const img = S.image;
  const checks = [];
  if (img.zirah && img.iso) checks.push('A Zirah .iso: a startup (EFI) partition and a Zirah system, written to the stick byte for byte');
  else if (img.iso) {
    checks.push('An ISO that can start a PC from a USB stick: it has a partition table of its own');
    if (img.iso.uefi) checks.push('A startup (EFI) partition, for PCs that start the UEFI way');
  } else if (img.zirah) checks.push('A Zirah disk image: a startup (EFI) partition and a Zirah system');
  if (img.signed) checks.unshift(img.downloaded ? 'Downloaded from Zirah’s releases; its list of files carries both of Zirah’s signatures' : 'Signed by Zirah: the list of files beside it carries both of Zirah’s signatures');
  else if (img.listed) checks.unshift(`Described by the file beside it (${img.listed.version ? 'Zirah ' + esc(img.listed.version) : 'its parts'}): no signed list with it, so it’s read through before anything is erased`);
  if (img.parts && img.parts.length > 1) checks.push(`Packed with zstd in ${img.parts.length} parts (${img.parts.map((p) => (p.size / 1e9).toFixed(1)).join(' + ')} GB), joined and unpacked as it’s written`);
  else if (img.compression !== 'none') checks.push(`Packed with ${img.compression === 'zstd' ? 'zstd' : 'xz'} (${fmtSize(img.fileSize)}): unpacked as it’s written`);
  if (!img.incomplete) checks.push(`Fits on sticks of ${stickFor(stickNeed(img))} or more`);
  let notes = '';
  if (img.incomplete && img.iso) {
    // A Zirah .iso's partition table must fit in the file too.
    const says = img.zirah ? Math.max(img.iso.volumeBytes, img.gpt ? img.gpt.diskBytes : 0) : img.iso.volumeBytes;
    notes += banner(k, 'danger', `This ${img.zirah ? '.iso' : 'ISO'} looks incomplete`, `It says it holds ${fmtSize(says)} but the file holds ${fmtSize(img.size)}. The download may have stopped early: download it again.`);
  } else if (img.incomplete) {
    const table = img.gpt ? img.gpt.diskBytes : 0;
    notes += banner(k, 'danger', 'This image looks incomplete, or is still being built', `Its partition table describes ${fmtSize(table)} but the file holds ${fmtSize(img.size)}. Wait for the build to finish, or build it again.`);
  } else if (kindOf(img) === 'iso' && !img.iso.uefi) {
    notes += banner(k, 'warn', 'This ISO starts PCs only the older (BIOS) way', 'Most PCs made in the last ten years start the UEFI way. On those, turn on “Legacy” or “CSM” start-up in the PC’s firmware settings first. It can still be written.');
  } else if (!img.zirah && !img.iso) {
    notes += banner(k, 'warn', 'This doesn’t look like a Zirah image', 'It has no startup (EFI) partition with a Zirah system next to it. It can still be written, if you’re sure it’s the right file.');
  }
  if (img.newerBuild) {
    const where = img.newerBuild.path.split(/[\\/]/).slice(-3, -1).join('/');
    notes += banner(k, 'warn', 'A newer Zirah build is next to this one', `${where} was built ${fmtDate(img.newerBuild.built)}, after this image, so this one may be missing recent work. Build a fresh USB image first, or write this one anyway.`);
  }
  const arch = img.arch === 'x86_64' ? 'x86_64' : img.arch === 'arm64' ? 'arm64' : '';
  const peek = notes ? '' : kindOf(img) === 'iso' ? `
    <span style="flex-grow:1"></span>
    ${card(k, `${tile(k, ICON.disc, 38, 20)}
      <span style="display:flex;flex-direction:column;gap:2px;flex:1;min-width:0;">
        <span style="font-weight:600;">Another system, not Zirah</span>
        <span style="font-size:12px;line-height:1.45;color:${c.muted};">The stick starts what’s inside this ISO, with its own menus. Its makers’ guide says how to install it.</span>
      </span>`, 'display:flex;align-items:center;gap:14px;padding:12px 14px;flex-shrink:0;margin-bottom:4px;', 'Another system')}` : `
    <span style="flex-grow:1"></span>
    <div style="display:flex;flex-direction:column;gap:8px;flex-shrink:0;padding-bottom:4px;">
      <span style="font-size:12px;font-weight:600;color:${c.muted};">What you get</span>
      <div style="display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px;">
        ${[[FIRST_LOOK[k.name][0], `${FIRST_LOOK[k.name][1]}, in ${k.name}`, true],['look/shot-apps.jpg', slideOf('look/shot-apps.jpg')[1]], ['look/shot-online.jpg', slideOf('look/shot-online.jpg')[1]]].map(([src, cap, own]) => `<figure style="margin:0;display:flex;flex-direction:column;gap:6px;min-width:0;">
          <img src="${src}" alt="" style="width:100%;height:118px;object-fit:cover;${c.mono && !own ? 'filter:grayscale(1) contrast(1.15);' : ''}border-radius:${c.ir}px;border:${c.mono || c.classic ? '1px solid #000000' : 'none'};box-shadow:${c.mono || c.classic ? 'none' : c.dark ? '0 0 0 1px rgba(255,255,255,0.18)' : '0 0 0 1px rgba(15,23,42,0.08), 0 4px 12px rgba(15,23,42,0.10)'};">
          <figcaption style="font-size:12px;color:${c.muted};overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(cap)}</figcaption>
        </figure>`).join('')}
      </div>
    </div>`;
  return `
    ${title(k, 'This goes on the stick')}
    ${card(k, `${imageTile(k, 64, img)}
      <span style="display:flex;flex-direction:column;gap:6px;flex-grow:1;min-width:0;">
        <span style="font-size:15px;font-weight:600;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;" title="${esc(img.path)}">${esc(img.fileName)}</span>
        <span style="color:${c.muted};">${esc(archLabel(img))}</span>
        <span style="display:flex;gap:6px;flex-wrap:wrap;">${chip(k, esc(fmtSize(img.size)))}${arch ? chip(k, esc(arch), `font-family:${c.monoFont};font-size:11px;`) : ''}${img.iso ? chip(k, img.zirah ? '.iso' : 'ISO', `font-family:${c.monoFont};font-size:11px;`) : ''}${chip(k, 'Built ' + esc(fmtAgo(img.built)), '', '')}</span>
      </span>
      ${button(k, 'Choose another…', 'choose', 'secondary', { style: 'flex-shrink:0;align-self:flex-start', small: true })}`, 'display:flex;align-items:center;gap:16px;padding:16px;flex-shrink:0;', 'Image')}
    <ul aria-label="What was checked" style="margin:0;padding:0;list-style:none;display:flex;flex-direction:column;gap:7px;flex-shrink:0;">
      ${img.pre ? preLine(k, img) : ''}
      ${checks.map((x) => `<li style="display:flex;align-items:center;gap:10px;"><span aria-hidden="true" style="width:18px;height:18px;flex-shrink:0;border-radius:${c.dotR};background:${c.okTint};border:${c.okRing};box-sizing:border-box;color:${c.ok};display:flex;align-items:center;justify-content:center;">${svg(ICON.check, 11, 'currentColor', 3.2)}</span><span>${esc(x)}</span></li>`).join('')}
      ${img.listed && img.listed.stage ? `<li style="display:flex;align-items:center;gap:10px;"><span aria-hidden="true" style="width:18px;height:18px;flex-shrink:0;box-sizing:border-box;border-radius:${c.dotR};border:1.5px solid ${c.muted};color:${c.muted};display:flex;align-items:center;justify-content:center;font-size:11px;font-weight:700;font-family:${c.font};">i</span><span>${esc(stageNote(img.listed.stage))}</span></li>` : ''}
      ${img.pre ? '' : `<li style="display:flex;align-items:center;gap:10px;color:${c.muted};"><span aria-hidden="true" style="width:18px;flex-shrink:0;"></span>Built ${esc(fmtDate(img.built))}</li>`}
    </ul>
    ${notes}
    ${peek}`;
}

// The check before anything is erased: every part read, unpacked and
// fingerprinted, in the background from the moment the image is chosen.
function preLine(k, img) {
  const { c } = k;
  const p = img.pre;
  if (p.done >= p.total) {
    return `<li style="display:flex;align-items:center;gap:10px;"><span aria-hidden="true" style="width:18px;height:18px;flex-shrink:0;border-radius:${c.dotR};background:${c.okTint};border:${c.okRing};box-sizing:border-box;color:${c.ok};display:flex;align-items:center;justify-content:center;">${svg(ICON.check, 11, 'currentColor', 3.2)}</span><span>${img.signed ? `Every ${img.parts.length > 1 ? 'part' : 'byte'} matches Zirah’s signed list${img.parts.length > 1 ? ', byte for byte' : ''}` : img.listed ? `Every ${img.parts.length > 1 ? 'part matches its description, byte for byte' : 'byte matches its description'}` : `Read through: all ${fmtSize(img.size)} unpacks cleanly, as its header says`}</span></li>`;
  }
  const pct = Math.round(p.done / p.total * 100);
  return `<li style="display:flex;align-items:center;gap:10px;"><span aria-hidden="true" style="width:18px;height:18px;flex-shrink:0;display:flex;align-items:center;justify-content:center;">${spinner(15, c.accent, 3)}</span>
    <span style="flex:1;display:flex;flex-direction:column;gap:5px;min-width:0;"><span>${img.signed ? 'Checking it against Zirah’s signed list' : img.listed ? 'Checking it against its description' : 'Reading it through before anything can be erased'} · <span id="pre-pct" style="font-variant-numeric:tabular-nums;">${pct}%</span></span>
    <span style="height:5px;border-radius:3px;background:${c.track};overflow:hidden;max-width:360px;"><span id="pre-fill" style="display:block;height:100%;width:${pct}%;background:${c.fill};"></span></span></span></li>`;
}

function dlNumbers() {
  const R = S.dl;
  const pct = Math.min(100, Math.floor(R.done / Math.max(R.total, 1) * 100));
  const line = R.stage === 'list' ? 'Fetching Zirah’s signed list of files…'
    : R.stage === 'checking' ? 'Checking every part against Zirah’s signed list…'
      : `${R.parts > 1 ? `Part ${R.part} of ${R.parts} · ` : ''}${fmtSize(R.done)} of ${fmtSize(R.total)}${R.rate ? ` · ${fmtRate(R.rate)} · ${fmtLeft(R.total - R.done, R.rate)}` : ''}`;
  return { pct, line };
}

// Downloading a release, part by part, with the slideshow
function screenDownloading(k) {
  const { c } = k;
  const R = S.dl;
  const { pct, line } = dlNumbers();
  const STEPS = ['Signed list', 'Downloading', 'Checked'];
  const at = { list: 0, downloading: 1, checking: 2 }[R.stage] ?? 1;
  const stages = STEPS.map((label, i) => {
    const icon = i < at ? svg(ICON.check, 12, c.ok, 3.2) : i === at ? spinner(11, c.accent, 3.4)
      : `<span style="width:8px;height:8px;box-sizing:border-box;border-radius:${c.dotR};border:1.5px solid ${c.faint};"></span>`;
    return `<li style="display:flex;align-items:center;gap:5px;color:${i > at ? c.faint : i === at ? c.text : c.muted};font-weight:${i === at ? 600 : 400};"><span aria-hidden="true" style="width:12px;height:12px;display:flex;align-items:center;justify-content:center;">${icon}</span>${label}</li>`;
  }).join(`<li aria-hidden="true" style="width:10px;height:1px;background:${c.line};"></li>`);
  return `
    <div style="display:flex;flex-direction:column;gap:10px;flex-shrink:0;">
      <div style="display:flex;align-items:flex-end;gap:12px;">
        <span style="display:flex;flex-direction:column;gap:4px;flex:1;min-width:0;">
          <h2 style="font-size:20px;line-height:1.2;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};">Downloading ${esc(R.name)} for ${S.dlArch === 'arm64' ? 'ARM computers' : '64-bit PCs'}</h2>
          <span id="dl-line" style="color:${c.muted};font-size:12.5px;font-variant-numeric:tabular-nums;">${esc(line)}</span>
          ${R.from && R.from.why !== 'release' ? `<span style="color:${c.muted};font-size:12px;">${esc(R.from.words)}. Every byte is still checked against Zirah’s signatures.</span>` : ''}
        </span>
        <span id="dl-pct" style="font-size:34px;line-height:1;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.02em'};font-variant-numeric:tabular-nums;">${pct}%</span>
      </div>
      <div id="dl-bar" class="bar" role="progressbar" aria-label="Downloading" aria-valuenow="${pct}" style="height:10px;box-sizing:border-box;border-radius:${c.square ? 0 : 5}px;background:${c.track};border:${c.trackBorder};overflow:hidden;">
        ${c.mono || c.classic ? `<span id="dl-fill" style="display:block;height:100%;width:${pct}%;background:${c.fill};"></span>` : `<span id="dl-fill" class="sheen" style="display:block;height:100%;width:${pct}%;--fill:${c.fill};border-radius:inherit;"></span>`}
      </div>
      <ol id="dl-stages" aria-label="Stages" style="margin:0;padding:0;list-style:none;display:flex;align-items:center;gap:8px;font-size:12px;">${stages}</ol>
    </div>
    ${showcase(k)}
    ${muted(k, 'Saved in Downloads › Zirah, so another stick needs no download. If it stops, even after a restart, it carries on where it left off.', 'font-size:12px;line-height:1.5;flex-shrink:0;')}`;
}

function screenNoStick(k) {
  const { c } = k;
  return `
    <div style="flex-grow:1;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px;text-align:center;">
      <span style="height:150px;display:flex;align-items:flex-end;">${stickArt(k, 132, true)}</span>
      <h2 style="font-size:22px;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};margin-top:6px;">Plug in a USB stick</h2>
      <span style="max-width:400px;line-height:1.5;color:${c.muted};">${S.image ? stickFor(stickNeed(S.image)) : '8 GB'} or more. Everything on it is erased, so use one without files you need.</span>
      <span style="display:flex;align-items:center;gap:8px;font-size:12px;color:${c.muted};margin-top:4px;">${spinner(14, c.accent)} It shows up here as soon as it’s plugged in</span>
    </div>`;
}

function screenStick(k) {
  const { c } = k;
  const rows = S.disks.map((d) => {
    const a = assess(d);
    const on = a.ok && S.sel === d.id;
    const icon = d.bus === 'SD card' ? ICON.card : d.size > LARGE ? ICON.drive : ICON.stick;
    return `<button type="button" role="radio" aria-checked="${on}" ${a.ok ? '' : 'disabled'} data-act="pick" data-arg="${esc(d.id)}" class="row"
      style="display:grid;grid-template-columns:18px 40px minmax(0,1fr) auto;align-items:center;gap:14px;padding:11px 14px;border-radius:${c.cr}px;border:${c.cardBorder};background:${on ? c.selTint : c.cardBg};box-shadow:${on ? '0 0 0 2px ' + c.accent : c.cardShadow};color:${c.text};text-align:left;font-size:13px;opacity:${a.ok ? 1 : 0.5};">
      <span aria-hidden="true" style="width:16px;height:16px;box-sizing:border-box;border-radius:${c.dotR};border:${on ? '5px solid ' + c.accent : '1.5px solid ' + (c.dark ? 'rgba(255,255,255,0.45)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.3)')};background:${on ? '#FFFFFF' : 'transparent'};"></span>
      ${tile(k, icon, 40, 22)}
      <span style="display:flex;flex-direction:column;gap:3px;min-width:0;">
        <span style="font-weight:600;font-size:14px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(d.name)} <span style="font-weight:400;color:${c.muted};">· ${fmtSize(d.size)}</span></span>
        <span style="font-size:12px;color:${c.muted};overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(d.bus)} · ${esc(a.why)}</span>
      </span>
      ${chip(k, esc(d.displayId), `font-family:${c.monoFont};font-size:11.5px;`)}
    </button>`;
  });
  return `
    ${title(k, 'Choose the USB stick', 'Only USB sticks and other removable disks are listed. This computer’s own disks never are.')}
    ${S.notice ? banner(k, 'warn', S.notice, '') : ''}
    <div role="radiogroup" aria-label="USB sticks" style="display:flex;flex-direction:column;gap:9px;overflow-y:auto;min-height:0;padding:3px;margin:-3px;">${rows.join('')}</div>
    <span style="flex-grow:1"></span>
    <label style="display:flex;align-items:center;gap:8px;font-size:12px;color:${c.muted};flex-shrink:0;">
      <input type="checkbox" data-act="large" ${S.allowLarge ? 'checked' : ''} style="margin:0;accent-color:${c.accent};">
      Allow disks over 300 GB (usually backup drives, not USB sticks)
    </label>`;
}

function screenConfirm(k) {
  const { c } = k;
  const d = chosen();
  const img = S.image;
  const ok = normName(S.typed) !== '' && normName(S.typed) === normName(d.shortName);
  const vols = d.volumes.length
    ? d.volumes.map((v) => `<span style="display:flex;align-items:center;gap:10px;min-width:0;">${svg(ICON.folder, 17, c.dz.icon, 1.8, 'style="flex-shrink:0"')}<span style="flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(volumeName(v))}${v.fs ? ` <span style="opacity:0.75;">· ${esc(v.fs)}</span>` : ''}</span><span style="flex-shrink:0;opacity:0.8;font-size:12px;">${v.size ? fmtSize(v.size) : ''}</span></span>`).join('')
    : `<span style="display:flex;align-items:center;gap:10px;">${svg(ICON.folder, 17, c.dz.icon, 1.8)}<span>Nothing readable on it</span></span>`;
  const mounted = d.volumes.find((v) => v.mount);
  const end = (art, name, sub) => `<span style="display:flex;align-items:center;gap:12px;min-width:0;flex:1;">${art}<span style="display:flex;flex-direction:column;gap:3px;min-width:0;"><span style="font-weight:600;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(name)}</span><span style="font-size:12px;color:${c.muted};overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(sub)}</span></span></span>`;
  return `
    <div style="display:flex;gap:14px;align-items:flex-start;flex-shrink:0;">
      <span aria-hidden="true" style="width:42px;height:42px;flex-shrink:0;box-sizing:border-box;border-radius:${c.dotR};background:${c.dz.soft};border:${c.mono || c.classic ? '1px solid #000000' : 'none'};color:${c.dz.icon};display:flex;align-items:center;justify-content:center;">${svg(ICON.warn, 22, 'currentColor', 2)}</span>
      <span style="display:flex;flex-direction:column;gap:5px;min-width:0;">
        <h2 style="font-size:21px;line-height:1.25;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};">Erase “${esc(d.name)}” and write ${esc(img.listed ? img.listed.name : kindOf(img) === 'zirah' ? 'Zirah' : kindOf(img) === 'iso' ? 'this ISO' : 'this image')}?</h2>
        <span style="line-height:1.5;color:${c.muted};">Everything on this ${fmtSize(d.size)} stick is replaced with ${what(img)}. This can’t be undone.</span>
      </span>
    </div>
    ${card(k, `${end(imageTile(k, 44, img), img.fileName, `${fmtSize(img.size)} · built ${fmtAgo(img.built)}`)}
      <span aria-hidden="true" style="flex-shrink:0;width:34px;height:34px;border-radius:${c.dotR};display:flex;align-items:center;justify-content:center;background:${c.chipBg};border:${c.chipBorder};color:${c.muted};">${svg(ICON.arrow, 18, 'currentColor', 2)}</span>
      ${end(`<span style="width:44px;height:44px;flex-shrink:0;display:flex;align-items:center;justify-content:center;">${stickArt(k, 44)}</span>`, d.name, `${fmtSize(d.size)} · ${d.displayId}`)}`, 'display:flex;align-items:center;gap:14px;padding:14px 16px;flex-shrink:0;', 'What happens')}
    <div style="display:flex;flex-direction:column;gap:8px;padding:12px 14px;border-radius:${c.cr}px;background:${c.dz.bg};border:${c.dz.border};color:${c.dz.text};flex-shrink:0;">
      <span style="display:flex;align-items:center;gap:8px;"><span style="font-weight:600;flex:1;">Erased from the stick</span>${mounted ? button(k, 'Show its files', 'showFiles', 'secondary', { small: true, arg: mounted.mount }) : ''}</span>
      ${vols}
    </div>
    <div style="display:flex;flex-direction:column;gap:8px;flex-shrink:0;">
      <label for="usb-confirm" style="font-weight:500;">To confirm, type the stick’s short name: ${chip(k, esc(d.shortName), `font-family:${c.monoFont};margin-left:2px;`)}</label>
      <span style="display:flex;align-items:center;gap:12px;">
        <input id="usb-confirm" value="${esc(S.typed)}" autocomplete="off" autocapitalize="off" spellcheck="false" placeholder="${esc(d.shortName)}"
          style="width:230px;height:38px;padding:0 12px;box-sizing:border-box;border-radius:${c.fr}px;border:2px solid ${c.accent};background:${c.fieldBg};color:${c.fieldText};font-family:${c.monoFont};font-size:14px;outline:none;">
        <span id="typed-ok" style="display:${ok ? 'flex' : 'none'};align-items:center;gap:6px;color:${c.ok};font-weight:600;">${svg(ICON.check, 16, 'currentColor', 2.8)}Matches</span>
      </span>
    </div>
    <span style="flex-grow:1"></span>
    ${img.pre && img.pre.done < img.pre.total
      ? `<span style="display:flex;align-items:center;gap:8px;font-size:12px;color:${c.muted};flex-shrink:0;">${spinner(13, c.accent, 3)} <span>Still checking the image (<span id="pre-pct">${Math.round(img.pre.done / img.pre.total * 100)}%</span>). Erasing waits until it’s done, so a missing or damaged part never costs you the stick.</span></span>`
      : muted(k, `${sys().next} If the stick is unplugged or another one is plugged in, you’re asked again.`, 'font-size:12px;line-height:1.5;flex-shrink:0;')}`;
}

function screenPermission(k) {
  const { c } = k;
  const d = chosen();
  return `
    <div style="flex-grow:1;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px;text-align:center;">
      <span aria-hidden="true" style="position:relative;width:96px;height:96px;display:flex;align-items:center;justify-content:center;color:${c.tileInk};">
        <span style="position:absolute;top:10px;right:10px;bottom:10px;left:10px;border-radius:${c.dotR};background:${c.tileBg};border:${c.tileBorder};"></span>
        <span style="position:absolute;left:0;top:0;">${spinner(96, c.accent, 0.9)}</span>
        <span style="position:relative;">${svg(ICON.shield, 34, 'currentColor', 1.7)}</span>
      </span>
      <h2 style="font-size:22px;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};">Waiting for permission</h2>
      <span style="max-width:430px;line-height:1.5;">${esc(sys().perm)}</span>
      ${muted(k, `Zirah USB Maker needs it to write to ${d ? d.name : 'the stick'} directly. It’s used for this stick only, and not kept.`, 'max-width:430px;font-size:12px;line-height:1.5')}
    </div>`;
}

const STAGES = ['Ready', 'Writing', 'Checking', 'Ejecting'];
function stageIndex() {
  return { preparing: 0, writing: 1, verifying: 2, ejecting: 3 }[S.stage] ?? 0;
}
function progressNumbers() {
  const p = S.progress;
  const verifying = S.stage === 'verifying' || S.stage === 'ejecting';
  const pct = S.stage === 'preparing' ? 0 : S.stage === 'ejecting' ? 100 : p.total ? Math.min(100, Math.floor((p.done / p.total) * 100)) : 0;
  const line = S.stage === 'preparing' ? 'Unmounting the stick and clearing its old partition table…'
    : S.stage === 'ejecting' ? 'Ejecting the stick…'
    : `${fmtSize(p.done)} of ${fmtSize(p.total)}${verifying ? ' read back' : ''} · ${fmtRate(p.rate)} · ${fmtLeft(p.total - p.done, p.rate)}`;
  return { pct, line };
}
function stagesHtml(k) {
  const { c } = k;
  const at = stageIndex();
  return STAGES.map((label, i) => {
    const icon = i < at ? svg(ICON.check, 12, c.ok, 3.2) : i === at ? spinner(11, c.accent, 3.4)
      : `<span style="width:8px;height:8px;box-sizing:border-box;border-radius:${c.dotR};border:1.5px solid ${c.faint};"></span>`;
    return `<li ${i === at ? 'aria-current="step"' : ''} style="display:flex;align-items:center;gap:5px;color:${i > at ? c.faint : i === at ? c.text : c.muted};font-weight:${i === at ? 600 : 400};">
      <span aria-hidden="true" style="width:12px;height:12px;display:flex;align-items:center;justify-content:center;">${icon}</span>${label}${i < at ? '<span class="sr-only"> (done)</span>' : ''}
    </li>`;
  }).join(`<li aria-hidden="true" style="width:10px;height:1px;background:${c.line};"></li>`);
}
function screenProgress(k) {
  const { c } = k;
  const d = chosen();
  const name = d ? d.name : 'the stick';
  const verifying = S.stage === 'verifying' || S.stage === 'ejecting';
  const { pct, line } = progressNumbers();
  return `
    <div style="display:flex;flex-direction:column;gap:10px;flex-shrink:0;">
      <div style="display:flex;align-items:flex-end;gap:12px;">
        <span style="display:flex;flex-direction:column;gap:4px;flex:1;min-width:0;">
          <h2 id="ptitle" style="font-size:20px;line-height:1.2;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${esc(verifying ? 'Checking ' + name : `Writing ${what(S.image)} to ${name}`)}</h2>
          <span id="pline" style="color:${c.muted};font-size:12.5px;font-variant-numeric:tabular-nums;">${esc(line)}</span>
        </span>
        <span id="pct" style="font-size:34px;line-height:1;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.02em'};font-variant-numeric:tabular-nums;">${pct}%</span>
      </div>
      <div class="bar" role="progressbar" aria-label="${verifying ? 'Checking' : 'Writing'}" aria-valuemin="0" aria-valuemax="100" aria-valuenow="${pct}" id="bar" style="height:10px;box-sizing:border-box;border-radius:${c.square ? 0 : 5}px;background:${c.track};border:${c.trackBorder};overflow:hidden;">
        ${c.mono || c.classic
          ? `<span id="fill" style="display:block;height:100%;width:${pct}%;background:${c.fill};"></span>`
          : `<span id="fill" class="sheen" style="display:block;height:100%;width:${pct}%;--fill:${c.fill};border-radius:inherit;"></span>`}
      </div>
      <ol id="stages" aria-label="Stages" style="margin:0;padding:0;list-style:none;display:flex;align-items:center;gap:8px;font-size:12px;">${stagesHtml(k)}</ol>
    </div>
    ${showcase(k)}
    ${muted(k, verifying ? 'Reading back what was written, past any cache. So far the stick matches.' : 'Keep the stick plugged in. You can use the computer meanwhile.', 'font-size:12px;flex-shrink:0;')}`;
}

function screenDone(k) {
  const { c } = k;
  const s = S.summary || {};
  const step = (n, head, body) => card(k, `<span aria-hidden="true" style="width:24px;height:24px;flex-shrink:0;border-radius:${c.dotR};background:${c.tileBg};border:${c.tileBorder};color:${c.tileInk};display:flex;align-items:center;justify-content:center;font-size:12px;font-weight:700;">${n}</span>
    <span style="display:flex;flex-direction:column;gap:5px;min-width:0;"><span style="font-weight:600;font-size:13.5px;">${head}</span><span style="font-size:12.5px;line-height:1.55;color:${c.muted};">${body}</span></span>`, 'display:flex;gap:12px;align-items:flex-start;padding:15px 15px 16px;');
  const zirah = kindOf(S.image) === 'zirah';
  const winNote = S.info.computer === 'Windows'
    ? `<span style="font-size:12px;line-height:1.5;color:${c.muted};flex-shrink:0;">If Windows offers to format the stick, choose <strong style="font-weight:600;color:${c.text};">Cancel</strong>: it can’t read ${zirah ? 'Zirah’s partitions' : 'every partition on it'}, and formatting would erase them.</span>` : '';
  const bootMenu = `Plug the stick in and, as the PC starts, press ${kbd(k, 'F12')} Dell, Lenovo · ${kbd(k, 'F11')} MSI · ${kbd(k, 'F8')} ASUS · ${kbd(k, 'F9')} or ${kbd(k, 'Esc')} HP`;
  // Secure Boot: the stick carries Zirah's key, and the PC's blue screen asks
  // once to trust it ("Show me how": the pictured guide, screenSecureBoot)
  const secureBoot = card(k, `<span aria-hidden="true" style="width:24px;height:24px;flex-shrink:0;border-radius:${c.dotR};background:${c.tileBg};border:${c.tileBorder};color:${c.tileInk};display:flex;align-items:center;justify-content:center;font-size:12px;font-weight:700;">1</span>
    <span style="display:flex;flex-direction:column;gap:5px;min-width:0;flex:1;">
      <span style="font-weight:600;font-size:13.5px;">If this PC uses Secure Boot</span>
      <span style="font-size:12.5px;line-height:1.55;color:${c.muted};">Its blue screen asks once to trust Zirah’s key, which is on the stick.</span>
      <span style="display:flex;align-items:center;gap:10px;margin-top:4px;">${button(k, 'Show me how', 'sbGuide', 'secondary', { small: true })}<span style="width:62px;flex-shrink:0;">${mokScreen(k, { tiny: true })}</span></span>
    </span>`, 'display:flex;gap:12px;align-items:flex-start;padding:15px 15px 16px;', 'If this PC uses Secure Boot');
  const bios = kindOf(S.image) === 'iso' && !S.image.iso.uefi;
  const steps = zirah ? `
      ${secureBoot}
      ${step(2, 'Open the boot menu', bootMenu)}
      ${step(3, 'Choose the stick’s UEFI entry', 'Zirah’s start menu shows for a few seconds (Repair Zirah is in it too), then Zirah starts.')}
      ${step(4, 'No login screen?', 'Some NVIDIA cards need it: restart and choose <strong style="font-weight:600;">Zirah (safe graphics)</strong>.')}` : `
      ${step(1, 'Open the boot menu', bootMenu)}
      ${bios
        ? step(2, 'Choose the stick', 'This ISO starts only the older (BIOS) way: if the stick isn’t listed, turn on <strong style="font-weight:600;">Legacy</strong> or <strong style="font-weight:600;">CSM</strong> start-up in the PC’s firmware settings.')
        : step(2, 'Choose the stick', 'If it’s listed twice, choose the entry that says UEFI.')}
      ${step(3, 'Stopped by Secure Boot?', 'It lets only trusted systems start. Turn it off in the firmware settings (often F2, F10 or Del), or see the system’s guide.')}
      ${step(4, 'Then it’s that system', `What starts is the system inside the ${kindOf(S.image) === 'iso' ? 'ISO' : 'image'}, with its own menus. Its makers’ guide explains installing it.`)}`;
  return `
    <div style="display:flex;align-items:center;gap:16px;flex-shrink:0;">
      <span aria-hidden="true" style="position:relative;flex-shrink:0;">${!zirah ? imageTile(k, 58, S.image) : k.mark.metal ? mark(k, 60) : mark(k, 56)}
        <span style="position:absolute;right:-5px;bottom:-3px;width:26px;height:26px;box-sizing:border-box;border-radius:${c.dotR};background:${c.mono ? '#FFFFFF' : c.ok};border:${c.mono ? '2px solid #000000' : '3px solid ' + (c.dark ? '#14243D' : '#FFFFFF')};color:${c.mono ? '#000000' : '#FFFFFF'};display:flex;align-items:center;justify-content:center;">${svg(ICON.check, 13, 'currentColor', 3.4)}</span>
      </span>
      <span style="display:flex;flex-direction:column;gap:5px;min-width:0;">
        <h2 style="font-size:23px;line-height:1.2;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.015em'};">${what(S.image, true)} is on the stick</h2>
        ${muted(k, s.verified ? `Every byte on ${s.diskName} matches the ${kindOf(S.image) === 'iso' ? 'ISO' : 'image'}. It’s ejected, so you can unplug it now.` : `${what(S.image, true)} was written to ${s.diskName}, but not checked. It’s ejected, so you can unplug it now.`, 'line-height:1.5')}
      </span>
    </div>
    <span style="font-size:12px;font-weight:600;color:${c.muted};flex-shrink:0;margin-top:6px;">Start a PC from it</span>
    <div style="display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px;flex-shrink:0;margin-top:-6px;">
      ${steps}
    </div>
    ${winNote}
    <span style="flex-grow:1"></span>
    <div style="display:flex;align-items:center;gap:12px;flex-wrap:wrap;font-size:12px;color:${c.muted};flex-shrink:0;">
      ${S.dlDeleted ? '<span>The download was deleted from Downloads › Zirah.</span>' : S.image && S.image.downloaded ? `<span style="display:flex;align-items:center;gap:10px;">The download (${fmtSize(S.image.fileSize)}) stays in Downloads › Zirah for the next stick.<button type="button" data-act="dlDelete" style="padding:0;border:none;background:none;color:${c.accentText || c.accent};font:inherit;font-weight:600;text-decoration:underline;text-underline-offset:2px;">Delete it</button></span>` : zirah && !(S.image && S.image.signed) ? `<span>Test builds sign in as <span style="font-family:${c.monoFont};color:${c.text};">dev</span>, password <span style="font-family:${c.monoFont};color:${c.text};">zirah</span>, which everyone knows.</span>` : ''}
      <span style="flex:1"></span>
      <span style="font-family:${c.monoFont};font-size:11px;-webkit-user-select:text;user-select:text;" title="${esc(s.sha256 || '')}">SHA-256 ${esc(sha(s.sha256))}</span>
    </div>`;
}

// ---------------------------------------------------------------- Secure Boot
// The PC's own blue key screen (shim's MokManager), drawn small as it really
// looks: grey writing and lines on the firmware's blue, a thin frame around
// the screen, the title at the top, the menu centred in a thin box and the
// chosen line as a black bar that runs past the box (colours measured on
// QEMU's firmware, 3 Dec 2026). Not in the look's style: it's the PC's screen,
// not Zirah's. Mono keeps to one ink on one paper, like the rest of that look.
// m: { title, items: [[label, chosen]], center, foot, lines (the "Select Key"
// screen's three lines of text), fs (font size), tiny (no words: a thumbnail) }
function mokScreen(k, m) {
  const mono = k.c.mono;
  const bg = mono ? '#000000' : '#000098', ink = mono ? '#FFFFFF' : '#989898';
  const selBg = mono ? '#FFFFFF' : '#000000', selInk = mono ? '#000000' : '#989898';
  const box = (inner, top) =>
    `<span style="position:absolute;left:50%;top:${top}%;transform:translate(-50%,-50%);box-sizing:border-box;border:1px solid ${ink};padding:${m.tiny ? '2px 0' : '3px 0'};text-align:center;">${inner}</span>`;
  if (m.tiny) {
    // A menu line: a short grey stroke, on a black bar when it's the chosen one
    const bar = (w, sel) => `<span style="display:block;margin:0 ${sel ? -2 : 0}px;padding:1.5px 0;background:${sel ? selBg : 'transparent'};"><span style="display:block;width:${w}px;height:1.5px;margin:0 auto;background:${sel ? selInk : ink};"></span></span>`;
    return `<span aria-hidden="true" style="position:relative;display:block;width:100%;height:0;padding-top:50%;background:${bg};overflow:hidden;">
      <span style="position:absolute;top:2px;right:2px;bottom:2px;left:2px;border:1px solid ${ink};"></span>
      <span style="position:absolute;left:35%;right:35%;top:5px;height:1.5px;background:${ink};"></span>
      ${box(`<span style="display:block;width:28px;">${bar(16, false)}${bar(20, true)}${bar(18, false)}</span>`, 58)}
    </span>`;
  }
  const items = (m.items || []).map(([label, sel]) =>
    `<span style="display:block;margin:0 -3px;padding:0 9px;white-space:nowrap;line-height:1.5;${sel ? `background:${selBg};color:${selInk};` : ''}">${esc(label)}</span>`).join('');
  const lines = m.lines
    ? `<span style="position:absolute;left:0;right:0;top:15px;display:flex;flex-direction:column;align-items:center;gap:2.5px;">${[0.56, 0.68, 0.6].map((w) => `<span style="width:${w * 100}%;height:1.5px;background:${ink};opacity:0.8;"></span>`).join('')}</span>`
    : '';
  return `<span aria-hidden="true" style="position:relative;display:block;width:100%;height:0;padding-top:40%;background:${bg};color:${ink};font-family:${k.c.monoFont};font-size:${m.fs || 7.5}px;line-height:1.3;overflow:hidden;">
    <span style="position:absolute;top:3px;right:3px;bottom:3px;left:3px;border:1px solid ${ink};"></span>
    <span style="position:absolute;left:0;right:0;top:6px;text-align:center;white-space:nowrap;">${esc(m.title)}</span>
    ${lines}
    ${m.center ? `<span style="position:absolute;left:0;right:0;top:50%;transform:translateY(-50%);text-align:center;white-space:nowrap;">${esc(m.center)}</span>` : ''}
    ${items ? box(items, m.lines ? 67 : 54) : ''}
    ${m.foot ? `<span style="position:absolute;left:7px;bottom:6px;white-space:nowrap;">${esc(m.foot)}</span>` : ''}
  </span>`;
}

// "If this PC uses Secure Boot": the six screens the first start shows on a
// PC that doesn't know Zirah's key yet, in order, and the other way (turning
// Secure Boot off). Opened from the Done screen.
const MOK_STEPS = [
  ['Press a key within 10 seconds', { title: 'Shim UEFI key management', center: 'Press any key to perform MOK management', foot: 'Booting in 10 seconds', fs: 6.9 }],
  ['Choose Enroll key from disk', { title: 'Perform MOK management', items: [['Continue boot'], ['Enroll key from disk', true], ['Enroll hash from disk']] }],
  ['Choose the stick, then zirah-mok.der', { title: 'Select Key', lines: true, items: [['EFI/'], ['zirah-mok.der', true], ['loader/']] }],
  ['Choose Continue', { title: '[Enroll MOK]', items: [['View key 0'], ['Continue', true]] }],
  ['Choose Yes', { title: 'Enroll the key(s)?', items: [['No'], ['Yes', true]] }],
  ['Choose Reboot', { title: 'Perform MOK management', items: [['Reboot', true], ['Enroll key from disk'], ['Enroll hash from disk']] }]
];
function screenSecureBoot(k) {
  const { c } = k;
  const shots = MOK_STEPS.map(([caption, m], i) => '<li style="display:contents">' + card(k, `${mokScreen(k, m)}
    <span style="display:flex;gap:9px;align-items:flex-start;padding:6px 10px 7px;">
      <span aria-hidden="true" style="width:20px;height:20px;flex-shrink:0;box-sizing:border-box;border-radius:${c.dotR};background:${c.tileBg};border:${c.tileBorder};color:${c.tileInk};display:flex;align-items:center;justify-content:center;font-size:11px;font-weight:700;">${i + 1}</span>
      <span style="font-size:12px;font-weight:600;line-height:1.3;padding-top:2px;min-width:0;">${esc(caption)}</span>
    </span>`, 'overflow:hidden;display:flex;flex-direction:column;', `Step ${i + 1}: ${caption}`) + '</li>').join('');
  return `
    <div style="display:flex;flex-direction:column;gap:5px;flex-shrink:0;">
      <h2 style="font-size:20px;line-height:1.2;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};">If this PC uses Secure Boot</h2>
      <p style="margin:0;color:${c.muted};font-size:12.5px;line-height:1.5;">A PC with Secure Boot on starts only what it trusts. The first time this stick starts on one, its blue key screen asks once to trust Zirah’s key, which is on the stick (<span style="font-family:${c.monoFont};font-size:12px;color:${c.text};">zirah-mok.der</span>).</p>
    </div>
    <ol aria-label="On the blue screen" style="margin:0;padding:0;list-style:none;display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px;flex-shrink:0;">${shots}</ol>
    <p style="margin:-6px 0 0;font-size:11.5px;line-height:1.5;color:${c.muted};flex-shrink:0;">Use the arrow keys and Enter: the mouse doesn’t work there. Then the stick starts Zirah; each PC asks only once. <span style="color:${c.text};">Missed the 10 seconds?</span> Restart with the stick in: the blue screen comes back.</p>
    ${card(k, `${svg(ICON.power, 16, c.muted, 2, 'style="flex-shrink:0;margin-top:1px"')}
      <span style="font-size:11.5px;line-height:1.5;color:${c.muted};"><span style="font-weight:600;color:${c.text};">Or turn Secure Boot off</span> in the PC’s firmware settings (often a key like F2, F10, F12 or Del as it starts). Zirah starts without the key, and once Zirah is installed you can turn Secure Boot on again: the installer gets the PC ready for it.</span>`,
      'display:flex;gap:10px;align-items:flex-start;padding:8px 12px;flex-shrink:0;margin-top:-6px;', 'Or turn Secure Boot off')}`;
}

const PROBLEM_TITLES = {
  mismatch: 'The stick doesn’t match the image',
  unplugged: 'The stick was unplugged',
  changed: 'A different stick is plugged in',
  permission: 'Permission wasn’t given',
  busy: 'Something is using the stick',
  imageChanged: 'The image changed while it was written',
  imageIncomplete: 'This image looks incomplete',
  imageUnreadable: 'The image couldn’t be read',
  notForUsb: 'This ISO can’t start from a USB stick',
  tooSmall: 'The stick is too small',
  tooLarge: 'That disk is over 300 GB',
  notConfirmed: 'The short name didn’t match',
  cancelled: 'Writing was stopped',
  io: 'Writing failed'
};
function screenProblem(k) {
  const { c } = k;
  const f = S.failure || { code: 'io', message: 'Something went wrong.' };
  const tips = f.code === 'mismatch'
    ? ['Try again. A loose plug can cause this.', 'Use another stick, preferably a well-known make.', 'Don’t trust this stick with files until it passes a capacity test.']
    : f.code === 'busy' ? ['Close any windows showing the stick’s files, then try again.']
    : f.code === 'permission' ? ['Try again, and allow Zirah USB Maker to make changes when asked.']
    : f.code === 'unplugged' || f.code === 'changed' ? ['Plug the stick in again and choose it once more.']
    : ['Try again, or use another stick.'];
  return `
    <div style="display:flex;gap:14px;align-items:flex-start;flex-shrink:0;">
      <span aria-hidden="true" style="width:42px;height:42px;flex-shrink:0;box-sizing:border-box;border-radius:${c.dotR};background:${c.dz.soft};border:${c.mono || c.classic ? '1px solid #000000' : 'none'};color:${c.dz.icon};display:flex;align-items:center;justify-content:center;">${svg(ICON.stop, 22, 'currentColor', 2)}</span>
      <span role="alert" style="display:flex;flex-direction:column;gap:5px;min-width:0;">
        <h2 style="font-size:21px;line-height:1.25;font-weight:600;letter-spacing:${c.mono ? 0 : '-0.012em'};">${esc(PROBLEM_TITLES[f.code] || 'Writing failed')}</h2>
        <span style="line-height:1.5;color:${c.muted};">${esc(f.message)}</span>
      </span>
    </div>
    ${card(k, `<span style="font-weight:600;">What you can do</span><ul style="margin:0;padding-left:18px;display:flex;flex-direction:column;gap:6px;line-height:1.45;">${tips.map((x) => `<li>${esc(x)}</li>`).join('')}</ul>`, 'display:flex;flex-direction:column;gap:8px;padding:14px 16px;flex-shrink:0;', 'What you can do')}
    ${f.detail ? `<span style="font-family:${c.monoFont};font-size:11px;color:${c.muted};-webkit-user-select:text;user-select:text;word-break:break-all;flex-shrink:0;">${esc(f.detail)}</span>` : ''}`;
}

function stopDialog(k) {
  const { c } = k;
  const checking = S.stage === 'verifying';
  return `<div style="position:absolute;top:40px;right:0;bottom:0;left:0;background:${c.pop.ov};display:flex;align-items:center;justify-content:center;">
    <div role="alertdialog" aria-label="${checking ? 'Skip the check?' : 'Stop writing?'}" style="width:420px;box-sizing:border-box;padding:22px;display:flex;flex-direction:column;gap:12px;border-radius:${c.square ? 0 : 12}px;background:${c.pop.bg};border:${c.pop.border};box-shadow:${c.pop.shadow};color:${c.text};">
      <span style="font-size:16px;font-weight:600;">${checking ? 'Skip the check?' : 'Stop writing?'}</span>
      <span style="line-height:1.5;color:${c.muted};">${checking ? `${what(S.image, true)} is written. The check makes sure the stick really kept every byte.` : S.stage === 'permission' ? 'Nothing has been written yet.' : 'The stick won’t start a PC until it’s written again, and its old files are already gone.'}</span>
      <div style="display:flex;justify-content:flex-end;gap:8px;margin-top:4px;">${button(k, checking ? 'Keep checking' : 'Keep writing', 'keepWriting', 'secondary')}${button(k, checking ? 'Skip' : 'Stop', 'stopNow', checking ? 'secondary' : 'danger')}</div>
    </div>
  </div>`;
}

// ---------------------------------------------------------------- the window
function footer(k) {
  const ready = S.image && !S.image.incomplete;
  const d = chosen();
  const okTyped = d && normName(S.typed) !== '' && normName(S.typed) === normName(d.shortName);
  const f = {
    Image: [[], [button(k, 'Next', 'next', 'primary', { disabled: true })]],
    'Image ready': [[button(k, 'Back', 'toImage')], [button(k, 'Next', 'toStick', 'primary', { disabled: !ready })]],
    'No stick': [[button(k, 'Back', 'toReady')], [button(k, 'Next', 'next', 'primary', { disabled: true })]],
    Stick: [[button(k, 'Back', 'toReady')], [button(k, 'Next', 'toConfirm', 'primary', { disabled: !d || !assess(d).ok })]],
    Confirm: [[button(k, 'Back', 'toStick')], [button(k, preRunning() ? 'Waiting for the check…' : 'Erase and write', 'write', 'danger', { disabled: !okTyped || preRunning(), id: 'write-btn' })]],
    Downloading: [[button(k, 'Stop', 'dlStop')], [button(k, 'Next', 'next', 'primary', { disabled: true })]],
    Permission: [[button(k, 'Cancel', 'askStop')], []],
    Writing: [[button(k, 'Stop', 'askStop')], []],
    Verifying: [[button(k, 'Skip the check', 'askStop', 'text')], []],
    Done: [[button(k, 'Make another stick', 'another')], [button(k, 'Done', 'quit', 'primary')]],
    'Secure Boot': [[button(k, 'Back', 'toDone')], [button(k, 'Done', 'quit', 'primary')]],
    Problem: [[button(k, 'Choose another stick', 'toStick')], [button(k, 'Try again', 'retry', 'primary')]]
  }[S.step] || [[], []];
  return `<div style="display:flex;align-items:center;gap:8px;flex-shrink:0;padding:14px 0 16px;border-top:1px solid ${k.c.line};">${f[0].join('')}<span style="flex-grow:1"></span>${f[1].join('')}</div>`;
}

function railWriteText() {
  if (S.step === 'Confirm') return 'Type its name to confirm';
  if (S.step === 'Permission') return 'Waiting for permission';
  if (S.step === 'Writing') return S.stage === 'preparing' ? 'Getting the stick ready' : `Writing · ${progressNumbers().pct}%`;
  if (S.step === 'Verifying') return S.stage === 'ejecting' ? 'Ejecting' : `Checking · ${progressNumbers().pct}%`;
  if (S.step === 'Done' || S.step === 'Secure Boot') return S.summary && S.summary.verified ? 'Written and checked' : 'Written';
  if (S.step === 'Problem') return 'Didn’t finish';
  return 'Erase, write and check';
}

function rail(k) {
  const { c } = k;
  const phase = { Image: 1, Downloading: 1, 'Image ready': 1, 'No stick': 2, Stick: 2, Confirm: 3, Permission: 3, Writing: 3, Verifying: 3, Problem: 3, Done: 4, 'Secure Boot': 4 }[S.step] || 1;
  const d = chosen();
  const steps = [
    ['Image', S.step === 'Downloading' ? `Downloading · ${dlNumbers().pct}%` : S.image && phase > 1 || S.step === 'Image ready' ? `${S.image.fileName} · ${fmtSize(S.image.size)}` : 'Choose Zirah or an ISO'],
    ['USB stick', d && phase > 2 ? `${d.name} · ${fmtSize(d.size)}` : S.disks.length || phase < 2 ? 'Choose the one to erase' : 'Plug one in'],
    ['Write', railWriteText()]
  ];
  const items = steps.map(([label, sub], i) => {
    const n = i + 1, done = n < phase, cur = n === phase;
    const failed = cur && S.step === 'Problem';
    const dot = `<span style="width:26px;height:26px;box-sizing:border-box;border-radius:${c.dotR};display:flex;align-items:center;justify-content:center;font-size:12px;font-weight:700;flex-shrink:0;position:relative;z-index:1;
      background:${failed && !c.mono ? c.dz.icon : cur ? (c.mono ? '#000000' : c.accent) : done ? (c.mono ? '#FFFFFF' : c.ok) : c.dark ? 'rgba(255,255,255,0.08)' : c.mono || c.classic ? '#FFFFFF' : 'rgba(255,255,255,0.7)'};
      color:${cur || done ? (c.mono && done ? '#000000' : '#FFFFFF') : c.railMuted};
      border:${cur ? 'none' : done ? (c.mono ? '1.5px solid #000000' : 'none') : '1.5px solid ' + (c.dark ? 'rgba(255,255,255,0.35)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.18)')};
      box-shadow:${cur && !c.mono && !c.classic ? '0 0 0 4px ' + rgba(failed ? '#DC2626' : c.accent, c.dark ? 0.3 : 0.18) : 'none'};">${done ? svg(ICON.check, 13, 'currentColor', 3.2) : failed ? '!' : n}</span>`;
    return `<li ${cur ? 'aria-current="step"' : ''} style="display:flex;gap:12px;align-items:flex-start;position:relative;padding-bottom:${i < 2 ? 18 : 0}px;">
      ${i < 2 ? `<span aria-hidden="true" style="position:absolute;left:12px;top:26px;bottom:0;width:2px;background:${done ? (c.mono ? '#000000' : c.ok) : c.dark ? 'rgba(255,255,255,0.2)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.12)'};opacity:${done ? 0.7 : 1};"></span>` : ''}
      ${dot}
      <span style="display:flex;flex-direction:column;gap:2px;min-width:0;padding-top:3px;">
        <span style="font-size:13.5px;font-weight:${cur ? 700 : 600};color:${cur || done ? c.railText : c.railMuted};">${label}${done ? '<span class="sr-only"> (done)</span>' : ''}</span>
        <span ${n === 3 ? 'id="rail-write"' : n === 1 ? 'id="rail-image"' : ''} style="font-size:12px;color:${c.railMuted};overflow:hidden;text-overflow:ellipsis;white-space:nowrap;max-width:178px;">${esc(sub)}</span>
      </span>
    </li>`;
  }).join('');
  const busy = S.writing;
  const looks = LOOK_NAMES.map((name) => {
    const t = THEMES[name];
    const on = name === k.name;
    // A picture of Control Panel on that look's desktop
    return `<button type="button" data-act="look" data-arg="${esc(name)}" aria-label="${esc(name)}" aria-pressed="${on}" title="${esc(name)}: ${esc(t.desc)}" ${busy ? 'disabled' : ''} class="look"
      style="position:relative;width:100%;height:46px;padding:0;border-radius:${c.square ? 0 : 7}px;overflow:hidden;background:url(look/look-${LOOK_KEY[name]}.jpg) center / cover no-repeat, ${t.wall};
      border:${on ? `2px solid ${c.mono ? '#000000' : c.accent}` : `1px solid ${c.dark ? 'rgba(255,255,255,0.3)' : c.mono || c.classic ? '#000000' : 'rgba(15,23,42,0.15)'}`};box-shadow:${on && !c.mono && !c.classic ? '0 0 0 3px ' + rgba(c.accent, 0.25) : 'none'};opacity:${busy && !on ? 0.5 : 1};">
    </button>`;
  }).join('');
  return `<aside aria-label="Zirah USB Maker" style="display:flex;flex-direction:column;gap:20px;min-height:0;box-sizing:border-box;padding:20px 18px 18px;border-radius:${c.r}px;background:${c.railBg};border:${c.railBorder};box-shadow:${c.railShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.railText};">
    <div style="display:flex;align-items:center;gap:12px;">
      ${mark(k, 50)}
      <span style="display:flex;flex-direction:column;gap:1px;min-width:0;">
        <h1 style="font-size:24px;line-height:1.05;font-weight:700;letter-spacing:${c.mono ? 0 : '-0.02em'};">Zirah</h1>
        <span style="font-size:13px;color:${c.railMuted};font-weight:500;">USB Maker</span>
      </span>
    </div>
    <ol aria-label="Steps" style="margin:0;padding:0;list-style:none;display:flex;flex-direction:column;">${items}</ol>
    <span style="flex-grow:1"></span>
    <div style="display:flex;flex-direction:column;gap:8px;">
      <span style="display:flex;align-items:baseline;gap:6px;"><span style="font-size:12px;font-weight:600;">Zirah’s looks</span><span style="font-size:11.5px;color:${c.railMuted};">· ${esc(k.name)}</span></span>
      <div role="group" aria-label="Try Zirah’s looks" style="display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:7px;">${looks}</div>
      <span style="font-size:11.5px;line-height:1.45;color:${c.railMuted};">${esc(THEMES[k.name].desc)} Change it any time in Zirah.</span>
    </div>
  </aside>`;
}

function windowButtons(k, order) {
  const { c } = k;
  const w = c.wb;
  const b = (act, label, icon) =>
    `<button type="button" data-act="${act}" aria-label="${label}" class="wb" style="width:${w.size}px;height:${w.size}px;padding:0;border:${w.border};border-radius:${w.radius};background:${w.bg};box-shadow:${w.shadow};display:flex;align-items:center;justify-content:center;color:${w.glyph};">${svg(icon, 8, 'currentColor', 3.5)}</button>`;
  const gap = w.size >= 15 ? 4 : 7;
  const items = order.map((x) => (x === 'close' ? b('close', 'Close', ICON.close) : b('minimize', 'Minimize', ICON.minimize)));
  return `<div style="display:flex;gap:${gap}px;width:60px;${order[0] === 'minimize' ? 'justify-content:flex-end;' : ''}">${items.join('')}</div>`;
}

function render() {
  const k = tokens(S.info.theme);
  const { c } = k;
  document.documentElement.style.setProperty('--focus', c.mono ? '#000000' : c.accent);
  const right = S.info.computer === 'Windows';
  const body = {
    Image: screenImage, Downloading: screenDownloading, 'Image ready': screenReady, 'No stick': screenNoStick, Stick: screenStick, Confirm: screenConfirm,
    Permission: screenPermission, Writing: screenProgress, Verifying: screenProgress, Done: screenDone, 'Secure Boot': screenSecureBoot, Problem: screenProblem
  }[S.step](k);
  const focused = document.activeElement && document.activeElement.id;
  const stripes = c.stripes && c.stripes !== 'transparent'
    ? `<div data-tauri-drag-region aria-hidden="true" style="flex-grow:1;height:11px;margin:0 8px;background:${c.stripes};"></div>` : '<span data-tauri-drag-region style="flex-grow:1"></span>';
  document.getElementById('app').innerHTML = `
  <div class="win ${c.dark ? 'dark' : ''}" style="position:relative;width:100vw;height:100vh;display:flex;flex-direction:column;box-sizing:border-box;overflow:hidden;background:${c.wall};${c.wallPixel ? 'image-rendering:pixelated;' : ''}color:${c.text};font-family:${c.font};font-size:13px;">
    <div data-tauri-drag-region style="display:flex;align-items:center;gap:8px;height:40px;flex-shrink:0;padding:0 14px;box-sizing:border-box;background:${c.titleBg};border-bottom:${c.titleBorder};box-shadow:${c.titleShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.titleText};position:relative;z-index:2;">
      ${right ? '<span style="width:60px"></span>' : windowButtons(k, ['close', 'minimize'])}
      ${stripes}
      <span data-tauri-drag-region style="font-weight:600;">Zirah USB Maker</span>
      ${stripes}
      ${right ? windowButtons(k, ['minimize', 'close']) : '<span style="width:60px"></span>'}
    </div>
    <div style="flex-grow:1;min-height:0;display:grid;grid-template-columns:254px minmax(0,1fr);gap:14px;padding:14px;box-sizing:border-box;image-rendering:auto;">
      ${rail(k)}
      <main style="display:flex;flex-direction:column;min-height:0;min-width:0;box-sizing:border-box;padding:22px 24px 0;border-radius:${c.r}px;background:${c.sheetBg};border:${c.sheetBorder};box-shadow:${c.sheetShadow};-webkit-backdrop-filter:${c.blur};backdrop-filter:${c.blur};color:${c.text};">
        <div id="screen" style="display:flex;flex-direction:column;gap:16px;flex-grow:1;min-height:0;overflow:hidden;">${body}</div>
        ${footer(k)}
      </main>
    </div>
    ${S.stopAsk ? stopDialog(k) : ''}
  </div>`;
  if (S.step === 'Confirm') {
    const input = document.getElementById('usb-confirm');
    if (input && (focused === 'usb-confirm' || !focused)) {
      input.focus();
      input.setSelectionRange(input.value.length, input.value.length);
    }
  } else if (focused) {
    const el = document.getElementById(focused);
    if (el) el.focus();
  }
}

// Progress arrives several times a second: update the numbers in place so
// the spinners keep turning and the slideshow keeps fading.
function renderProgress() {
  const screen = { permission: 'Permission', preparing: 'Writing', writing: 'Writing', verifying: 'Verifying', ejecting: 'Verifying' }[S.stage];
  const pct = document.getElementById('pct');
  if (S.step !== screen || !pct) {
    S.step = screen;
    render();
    return;
  }
  const { pct: p, line } = progressNumbers();
  pct.textContent = p + '%';
  document.getElementById('pline').textContent = line;
  document.getElementById('fill').style.width = p + '%';
  document.getElementById('bar').setAttribute('aria-valuenow', p);
  const rw = document.getElementById('rail-write');
  if (rw) rw.textContent = railWriteText();
}

// ---------------------------------------------------------------- actions
function go(step) {
  S.step = step;
  S.stopAsk = false;
  render();
  if (['No stick', 'Stick', 'Confirm'].includes(step)) refreshDisks();
}

async function useImage(path) {
  if (!path || S.writing) return;
  S.checking = true;
  S.imageError = null;
  render();
  try {
    const img = await api.invoke('inspect_image', { path });
    img.parts = img.parts || [];
    img.signed = !!(img.listed && img.listed.signed);
    img.downloaded = !!(S.info.downloads && img.path.startsWith(S.info.downloads));
    // Read through in the background while the stick is chosen; erasing waits for it.
    img.pre = img.precheck && img.precheck !== 'none' ? { done: 0, total: 1 } : null;
    S.image = img;
    S.dlDeleted = false;
    S.checking = false;
    if (img.pre) api.invoke('start_precheck', { path: img.path }).catch(console.error);
    go('Image ready');
    announce('Image: ' + S.image.fileName);
  } catch (e) {
    S.checking = false;
    S.image = null;
    S.imageError = typeof e === 'object' && e ? e : { message: String(e) };
    go('Image');
  }
}

let refreshing = false;
async function refreshDisks() {
  if (refreshing) return;
  refreshing = true;
  try {
    const before = chosen();
    S.disks = await api.invoke('list_disks');
    const now = chosen();
    if (S.step === 'Confirm' && before && (!now || now.fingerprint !== before.fingerprint)) {
      S.sel = now && now.fingerprint === before.fingerprint ? S.sel : null;
      S.typed = '';
      S.notice = !now ? `“${before.name}” was unplugged. Choose the stick again.` : `“${before.name}” changed. Check it and choose it again.`;
      go(S.disks.length ? 'Stick' : 'No stick');
      return;
    }
    if (S.sel && !now) S.sel = null;
    if (S.step === 'No stick' && S.disks.length) return go('Stick');
    if (S.step === 'Stick' && !S.disks.length) return go('No stick');
    if (S.step === 'Stick' && !S.sel) {
      const usable = S.disks.filter((d) => assess(d).ok);
      if (usable.length === 1) S.sel = usable[0].id;
    }
    if (S.step === 'Stick' || S.step === 'No stick') render();
  } catch (e) {
    console.error(e);
  } finally {
    refreshing = false;
  }
}

const preRunning = () => !!(S.image && S.image.pre && S.image.pre.done < S.image.pre.total);

async function startWrite() {
  const d = chosen();
  if (!d || S.writing || preRunning()) return;
  S.writing = true;
  S.stage = 'permission';
  S.progress = { done: 0, total: S.image.size, rate: 0 };
  S.failure = null;
  S.summary = null;
  S.slide = 0;
  go('Permission');
  try {
    await api.invoke('start_write', { job: { image: S.image.path, disk: d, typed: S.typed, allowLarge: S.allowLarge, verify: true } });
  } catch (e) {
    S.writing = false;
    S.failure = typeof e === 'object' && e ? e : { code: 'io', message: String(e) };
    go('Problem');
  }
}

// The check before erasing: progress in place, a re-draw when it ends.
function onPrecheckEvent(e) {
  const img = S.image;
  if (!img || !img.pre || e.path !== img.path) return;
  if (e.type === 'progress') {
    img.pre = { done: e.done, total: Math.max(e.total, 1) };
    const pct = Math.round(img.pre.done / img.pre.total * 100) + '%';
    const el = document.getElementById('pre-pct');
    if (el) el.textContent = pct;
    const fill = document.getElementById('pre-fill');
    if (fill) fill.style.width = pct;
  } else if (e.type === 'passed') {
    img.pre = { done: img.pre.total, total: img.pre.total };
    announce('The image is checked');
    if (S.step === 'Image ready') render();
    if (S.step === 'Confirm') {
      // Re-drawn with what was typed kept, so the button wakes up if it matches.
      render();
      const input = document.getElementById('usb-confirm');
      if (input) input.dispatchEvent(new Event('input', { bubbles: true }));
    }
  } else if (e.type === 'failed') {
    if (S.writing) return;
    S.image = null;
    S.imageError = e.failure;
    S.sel = null;
    S.typed = '';
    announce(e.failure.message);
    go('Image');
  }
}

// ---------------------------------------------------------------- downloads
function dlFrom(info) {
  const rel = info && info.release;
  if (!rel) return null;
  const sizes = {};
  // An .iso when the description has one (0.9.12 on), else the .raw.zst or its parts.
  for (const i of rel.images) {
    const from = (rel.sources || {})[i.arch] || null;
    sizes[i.arch] = i.iso
      ? { iso: true, dl: i.iso.size, raw: i.iso.size, parts: 1, from }
      : { iso: false, dl: i.zst.size, raw: i.raw.size, parts: i.parts.length || 1, from };
  }
  const p = (info.pending || []).find((x) => x.version === rel.version && sizes[x.arch]);
  if (p) S.dlArch = p.arch;
  return { state: p ? 'resume' : 'offer', version: rel.version, name: rel.name || 'Zirah ' + rel.version, relStage: rel.stage || null, built: rel.built, sizes, done: p ? p.done : 0, total: p ? p.total : 0, part: 1, parts: 1, rate: 0, stage: 'list' };
}

async function lookForRelease() {
  if (!S.info.releases || S.downloading) return;
  S.dlLook = 'looking';
  S.dlLookFail = null;
  if (S.step === 'Image') render();
  try {
    const info = await api.invoke('release_info');
    S.dl = dlFrom(info);
    S.dlLook = S.dl ? 'idle' : 'none';
  } catch (e) {
    S.dl = null;
    S.dlLook = 'failed';
    S.dlLookFail = typeof e === 'object' && e ? e : { message: String(e) };
    // A list that isn't Zirah's is told plainly, not as a connection problem.
    if (S.dlLookFail.code === 'notSigned') S.imageError = S.dlLookFail;
  }
  if (S.step === 'Image') render();
}

function onDownloadEvent(e) {
  const R = S.dl;
  if (!R) return;
  if (e.type === 'stage') {
    R.stage = e.stage;
    if (S.step === 'Downloading') render();
  } else if (e.type === 'source') {
    R.from = { name: e.name, why: e.why, words: e.words };
    if (S.step === 'Downloading') render();
    if (e.why !== 'release') announce(e.words);
  } else if (e.type === 'progress') {
    Object.assign(R, { done: e.done, total: e.total, rate: e.rate, part: e.part, parts: e.parts });
    const el = document.getElementById('dl-pct');
    if (S.step !== 'Downloading' || !el) return;
    const { pct, line } = dlNumbers();
    el.textContent = pct + '%';
    document.getElementById('dl-line').textContent = line;
    document.getElementById('dl-fill').style.width = pct + '%';
    document.getElementById('dl-bar').setAttribute('aria-valuenow', pct);
    const ri = document.getElementById('rail-image');
    if (ri) ri.textContent = `Downloading · ${pct}%`;
  } else if (e.type === 'done') {
    S.downloading = false;
    S.dl = null;
    S.dlLook = 'idle';
    // Off the download screen first: it's drawn from S.dl, and useImage draws
    // the window at once (drawing it here froze it on "Checked")
    S.step = 'Image';
    announce('Downloaded and checked');
    useImage(e.path);
  } else if (e.type === 'failed') {
    S.downloading = false;
    if (e.code !== 'cancelled') S.imageError = e;
    announce(e.message);
    go('Image');
    lookForRelease();
  }
}

function onWriteEvent(e) {
  if (e.type === 'stage') {
    S.stage = e.stage;
    if (e.stage === 'writing' || e.stage === 'verifying') S.progress = { done: 0, total: S.image ? S.image.size : 0, rate: 0 };
    const before = S.step;
    renderProgress();
    if (S.step === before && (S.step === 'Writing' || S.step === 'Verifying')) {
      const k = tokens(S.info.theme);
      document.getElementById('stages').innerHTML = stagesHtml(k);
      const d = chosen();
      const name = d ? d.name : 'the stick';
      document.getElementById('ptitle').textContent = S.step === 'Verifying' ? 'Checking ' + name : `Writing ${what(S.image)} to ${name}`;
    }
    announce({ permission: 'Waiting for permission', preparing: 'Getting the stick ready', writing: 'Writing', verifying: 'Checking', ejecting: 'Ejecting' }[e.stage] || '');
  } else if (e.type === 'progress') {
    S.progress = { done: e.done, total: e.total, rate: e.rate };
    renderProgress();
  } else if (e.type === 'done') {
    S.writing = false;
    S.summary = e;
    go('Done');
    announce(`${what(S.image, true)} is on the stick`);
    autotestEnd(true, `wrote and checked ${e.bytes} bytes, sha256 ${e.sha256}`);
  } else if (e.type === 'failed') {
    S.writing = false;
    S.failure = e;
    go('Problem');
    announce(PROBLEM_TITLES[e.code] || 'Writing failed');
    autotestEnd(false, `${e.code}: ${e.message} ${e.detail || ''}`);
  }
}

const ACT = {
  choose: async () => {
    const path = await api.chooseFile();
    if (path) useImage(typeof path === 'string' ? path : path.path);
  },
  dlLook: () => lookForRelease(),
  dlStart: async () => {
    const R = S.dl;
    if (!R || S.downloading || !R.sizes[S.dlArch]) return;
    const sz = R.sizes[S.dlArch];
    Object.assign(R, { stage: 'list', done: R.state === 'resume' ? R.done : 0, total: sz.dl, part: 1, parts: sz.parts, rate: 0, from: null });
    S.imageError = null;
    S.downloading = true;
    go('Downloading');
    try {
      await api.invoke('start_download', { arch: S.dlArch });
    } catch (e) {
      S.downloading = false;
      S.imageError = typeof e === 'object' && e ? e : { message: String(e) };
      go('Image');
    }
  },
  dlStop: () => api.invoke('cancel_download'),
  dlDelete: async () => {
    const version = S.step === 'Done' ? S.image && S.image.listed && S.image.listed.version : S.dl && S.dl.version;
    if (!version) return;
    try {
      await api.invoke('delete_download', { version });
    } catch (e) {
      console.error(e);
      return;
    }
    if (S.step === 'Done') {
      S.dlDeleted = true;
      render();
    } else lookForRelease();
  },
  next: () => {},
  toImage: () => go('Image'),
  toReady: () => go('Image ready'),
  toStick: () => {
    S.notice = null;
    go(S.disks.length ? 'Stick' : 'No stick');
  },
  toConfirm: () => {
    S.typed = '';
    S.notice = null;
    go('Confirm');
  },
  pick: (id) => {
    S.sel = id;
    render();
  },
  large: () => {
    S.allowLarge = !S.allowLarge;
    const d = chosen();
    if (d && !assess(d).ok) S.sel = null;
    render();
  },
  look: (name) => {
    if (S.writing || !THEMES[name]) return;
    S.info.theme = name;
    render();
    announce('Look: ' + name);
  },
  slide: (n) => {
    S.slideHeldUntil = Date.now() + 20000;
    showSlide(Number(n));
  },
  showFiles: (path) => api.invoke('show_files', { path }).catch(() => {}),
  write: startWrite,
  askStop: () => {
    if (!S.writing) return go('Confirm');
    S.stopAsk = true;
    render();
  },
  keepWriting: () => {
    S.stopAsk = false;
    render();
  },
  stopNow: () => {
    S.stopAsk = false;
    api.invoke('cancel_write');
    render();
  },
  another: () => {
    S.sel = null;
    S.typed = '';
    go(S.disks.length ? 'Stick' : 'No stick');
  },
  retry: () => {
    S.typed = '';
    go(chosen() ? 'Confirm' : 'Stick');
  },
  sbGuide: () => go('Secure Boot'),
  dlArch: (a) => {
    S.dlArch = a;
    render();
  },
  toDone: () => go('Done'),
  quit: () => api.win.close(),
  close: () => {
    if (S.writing) return ACT.askStop();
    api.win.close();
  },
  minimize: () => api.win.minimize()
};

document.addEventListener('click', (e) => {
  const el = e.target.closest('[data-act]');
  if (!el || el.disabled || el.tagName === 'INPUT') return;
  const fn = ACT[el.dataset.act];
  if (fn) fn(el.dataset.arg);
});
document.addEventListener('change', (e) => {
  if (e.target.dataset && e.target.dataset.act === 'large') ACT.large();
});
document.addEventListener('input', (e) => {
  if (e.target.id !== 'usb-confirm') return;
  S.typed = e.target.value;
  const d = chosen();
  const typedOk = d && normName(S.typed) !== '' && normName(S.typed) === normName(d.shortName);
  // Erasing also waits for the image's check.
  const ok = typedOk && !preRunning();
  const btn = document.getElementById('write-btn');
  btn.disabled = !ok;
  btn.style.opacity = ok ? 1 : 0.45;
  btn.style.boxShadow = ok ? tokens(S.info.theme).c.btn.danger[3] : 'none';
  document.getElementById('typed-ok').style.display = typedOk ? 'flex' : 'none';
});
document.addEventListener('keydown', (e) => {
  if (e.key === 'Enter' && e.target.id === 'usb-confirm') {
    const btn = document.getElementById('write-btn');
    if (btn && !btn.disabled) startWrite();
  }
  if (e.key === 'Escape' && S.stopAsk) ACT.keepWriting();
});

// The slideshow moves on by itself while the stick is written, unless the
// pointer is over it or a dot was just clicked.
setInterval(() => {
  if (S.step !== 'Writing' && S.step !== 'Verifying' && S.step !== 'Downloading') return;
  if (Date.now() < S.slideHeldUntil) return;
  const fig = document.getElementById('show');
  if (!fig || fig.matches(':hover')) return;
  showSlide(S.slide + 1);
}, reducedMotion() ? 12000 : 7000);

// ---------------------------------------------------------------- autotest
// ZIRAH_USB_AUTOTEST_IMAGE (with ZIRAH_USB_TEST_TARGET) makes the window go
// through the whole flow by itself, then quit with the result: a check that
// the window and the engine work together.
function autotestEnd(ok, message) {
  if (S.info.autotest) api.invoke('autotest_finish', { ok, message });
}
async function autotest(image) {
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  await wait(400);
  await useImage(image);
  if (S.step !== 'Image ready') return autotestEnd(false, 'image: ' + JSON.stringify(S.imageError));
  for (let i = 0; i < 1200 && S.image && S.image.pre && S.image.pre.done < S.image.pre.total; i++) await wait(100);
  if (!S.image) return autotestEnd(false, 'check: ' + JSON.stringify(S.imageError));
  ACT.toStick();
  for (let i = 0; i < 20 && !S.disks.some((d) => d.test); i++) {
    await refreshDisks();
    await wait(250);
  }
  const target = S.disks.find((d) => d.test);
  if (!target) return autotestEnd(false, 'no test target listed');
  ACT.pick(target.id);
  ACT.toConfirm();
  const input = document.getElementById('usb-confirm');
  input.value = target.shortName;
  input.dispatchEvent(new Event('input', { bubbles: true }));
  await wait(200);
  document.getElementById('write-btn').click();
}

// ---------------------------------------------------------------- start
(async function start() {
  try {
    S.info = { ...S.info, ...(await api.invoke('app_info')) };
  } catch (e) {
    console.error(e);
  }
  if (!THEMES[S.info.theme]) S.info.theme = 'Frosted';
  render();
  api.listen('usb-write', onWriteEvent);
  api.listen('usb-precheck', onPrecheckEvent);
  api.listen('usb-download', onDownloadEvent);
  S.dlArch = S.info.arch === 'arm64' ? 'arm64' : 'x86-64';
  lookForRelease();
  if (T) {
    T.event.listen('tauri://drag-enter', () => {
      if (S.step === 'Image' || S.step === 'Image ready') {
        S.dragOver = true;
        render();
      }
    });
    T.event.listen('tauri://drag-leave', () => {
      S.dragOver = false;
      render();
    });
    T.event.listen('tauri://drag-drop', (e) => {
      S.dragOver = false;
      const p = e.payload && e.payload.paths && e.payload.paths[0];
      if (p && (S.step === 'Image' || S.step === 'Image ready')) useImage(p);
      else render();
    });
    api.win.onCloseRequested((event) => {
      if (S.writing) {
        event.preventDefault();
        ACT.askStop();
      }
    });
  }
  setInterval(() => {
    if (['No stick', 'Stick', 'Confirm'].includes(S.step)) refreshDisks();
  }, 1500);
  if (S.info.autotest) autotest(S.info.autotest);
})();
