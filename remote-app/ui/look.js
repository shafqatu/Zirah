// Zirah's looks for Zirah Remote's window: the tokens and the small pieces
// (buttons, cards, chips, the mark) exactly as Zirah USB Maker draws them
// (usb-maker/ui/app.js, from "looks" to "pieces"), so the two apps look alike
// in all six looks. Keep the two in step.
'use strict';
const esc = (v) => String(v ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);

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
