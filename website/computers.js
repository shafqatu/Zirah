// The list of computers people tried Zirah on (computers.html). It reads the
// rows from Zirah's report receiver, GET /v1/computers (src/problems/receiver),
// without cookies, and draws them with text only: nothing it reads becomes HTML.
// The page's Content-Security-Policy lets it ask that one address and no other.
(() => {
  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => [...el.querySelectorAll(s)];
  const main = $('[data-pc-from]');
  if (!main) return;

  // The 14 parts, in the order of the dots, and what each verdict means
  const PARTS = [['wifi', 'Wi-Fi'], ['bluetooth', 'Bluetooth'], ['speakers', 'Speakers'], ['mic', 'Microphone'], ['camera', 'Camera'],
    ['graphics', 'Graphics'], ['touchpad', 'Touchpad'], ['keys', 'Keys'], ['sleep', 'Sleep'], ['battery', 'Battery'],
    ['fingerprint', 'Fingerprint reader'], ['disk', 'Disk'], ['secureboot', 'Secure Boot'], ['printers', 'Printers']];
  const SAYS = { works: 'works', step: 'works after a step', notyet: 'not yet', nothere: 'none in this computer', untried: 'not tried' };

  const state = $('[data-pc-state]'), stateH = $('[data-pc-state-h]'), stateP = $('[data-pc-state-p]');
  const table = $('[data-pc-table]'), body = $('[data-pc-rows]'), legend = $('[data-pc-legend]');
  const none = $('[data-pc-none]'), find = $('[data-pc-find]'), count = $('[data-pc-count]');
  const chips = $$('[data-pc-only]');
  const say = (h, p) => { stateH.textContent = h; stateP.textContent = p; stateP.hidden = !p; state.hidden = false; };

  // Only what the receiver promises, of the lengths it allows; anything else is left out
  const line = (v, most) => typeof v === 'string' && v.length <= most && !/[\u0000-\u001f\u007f-\u009f]/.test(v) ? v.trim() : null;
  const rowOf = r => {
    if (!r || typeof r !== 'object') return null;
    const made = line(r.made, 7), maker = line(r.maker, 80), model = line(r.model, 80), cpu = line(r.cpu, 80), wifi = line(r.wifi, 80);
    const zirah = line(r.zirah, 20), arch = line(r.arch, 10);
    if (!made || !/^\d{4}-\d{2}$/.test(made) || maker === null || model === null || cpu === null || wifi === null || !zirah || !arch) return null;
    if (!(maker || model)) return null;
    const gpu = Array.isArray(r.gpu) ? r.gpu.slice(0, 3).map(g => line(g, 80)).filter(Boolean) : [];
    const parts = {};
    if (!r.parts || typeof r.parts !== 'object') return null;
    for (const [key] of PARTS) parts[key] = Object.hasOwn(SAYS, r.parts[key]) ? r.parts[key] : 'untried';
    return { made, maker, model, cpu, gpu, wifi, zirah, arch, parts };
  };

  const month = ym => {
    const [y, m] = ym.split('-').map(Number);
    const d = new Date(Date.UTC(y, m - 1, 1));
    return isNaN(d) ? ym : d.toLocaleDateString('en-GB', { month: 'long', year: 'numeric', timeZone: 'UTC' });
  };
  const plain = t => t.toLowerCase().normalize('NFD').replace(/[\u0300-\u036f]/g, '');
  const el = (tag, cls, text) => { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; };
  const cell = (label, ...kids) => { const td = el('td'); td.dataset.l = label; kids.forEach(k => td.append(k)); return td; };

  const draw = rows => {
    const drawn = rows.map(r => {
      const tr = el('tr');
      const name = [r.maker, r.model].filter(Boolean).join(' ');
      const th = el('th', null, name);
      th.scope = 'row';
      const chipsText = [r.cpu, ...r.gpu, r.wifi].filter(Boolean).join(' · ') || '–';
      const dots = el('span', 'pc-dots');
      dots.setAttribute('role', 'img');
      dots.setAttribute('aria-label', PARTS.map(([k, label]) => `${label} ${SAYS[r.parts[k]]}`).join(', '));
      for (const [k, label] of PARTS) {
        const d = el('i', `pc-dot v-${r.parts[k]}`);
        d.title = `${label}: ${SAYS[r.parts[k]]}`;
        d.setAttribute('aria-hidden', 'true');
        dots.append(d);
      }
      tr.append(th, cell('Chips', chipsText), cell('Zirah', `${r.zirah} · ${r.arch}`), cell('Month', month(r.made)), cell('Parts', dots));
      return { tr, r, text: plain([name, r.cpu, ...r.gpu, r.wifi].join(' ')) };
    });
    body.replaceChildren(...drawn.map(d => d.tr));
    let only = '';
    const show = () => {
      const words = plain(find.value).split(/\s+/).filter(Boolean);
      let n = 0;
      drawn.forEach(d => {
        const on = (!only || Object.values(d.r.parts).includes(only)) && words.every(w => d.text.includes(w));
        d.tr.hidden = !on; n += on;
      });
      none.hidden = n > 0;
      table.hidden = n === 0;
      count.textContent = `${n} computer${n === 1 ? '' : 's'}`;
    };
    find.addEventListener('input', show);
    chips.forEach(c => c.addEventListener('click', () => {
      only = c.dataset.pcOnly;
      chips.forEach(o => o.setAttribute('aria-pressed', String(o === c)));
      show();
    }));
    $('.pc-find').hidden = false;
    legend.hidden = false;
    show();
  };

  say('Reading the list…', '');
  const from = main.dataset.pcFrom;
  fetch(from, { credentials: 'omit', referrerPolicy: 'no-referrer', mode: 'cors', headers: { Accept: 'application/json' } })
    .then(res => { if (!res.ok) throw new Error(String(res.status)); return res.json(); })
    .then(got => {
      if (!got || got.format !== 1 || !Array.isArray(got.computers)) throw new Error('format');
      const rows = got.computers.slice(0, 2000).map(rowOf).filter(Boolean);
      if (!rows.length) {
        say('No computers listed yet', 'The first rows come from people who check their computer with Zirah Doctor from the install stick and tick “Also add this computer to the public list”. Yours could be the first.');
        return;
      }
      state.hidden = true;
      draw(rows);
    })
    .catch(() => say('The list can’t be read right now', 'Zirah’s report server didn’t answer. Try again in a few minutes.'));
})();
