// Ferrix's website: the desktop in six looks and taken apart, the list of
// features, and the download page drawn from the release data website/build.py
// puts in each page.
(() => {
  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => [...el.querySelectorAll(s)];
  const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  const data = (() => { try { return JSON.parse($('#release-data')?.textContent || 'null'); } catch { return null; } })();
  const rel = data && data.release;
  const repo = (data && data.repoUrl) || 'https://github.com/shafqatu/Ferrix';

  const mb = n => n >= 1e9 ? (n / 1e9).toFixed(n >= 1e10 ? 1 : 2).replace(/\.?0+$/, '') + '\u00a0GB' : Math.max(1, Math.round(n / 1e6)) + '\u00a0MB';
  const day = iso => { const d = new Date(iso); return isNaN(d) ? '' : d.toLocaleDateString('en-GB', { day: 'numeric', month: 'long', year: 'numeric' }); };

  // Is version a at least b? ("0.9.10" is newer than "0.9.4")
  const since = (a, b) => { const [x, y] = [a, b].map(v => String(v || '').split('.').map(Number)); for (let i = 0; i < 3; i++) if ((x[i] || 0) !== (y[i] || 0)) return (x[i] || 0) > (y[i] || 0); return true; };
  const version = rel ? String(rel.tag || '').replace(/^v/, '') : '';

  // The pill in the hero says which release is out.
  const pill = $('[data-pill]');
  if (pill && rel) {
    pill.textContent = `${rel.name} is out. See what’s new`;
    pill.title = `Released ${day(rel.published)}`;
    pill.classList.add('out');
  }
  // 0.9.4 is announced until it's released; then the same part tells what it brought.
  if (version && since(version, '0.9.4')) {
    const t = $('[data-next-title]'), tag = $('[data-next-tag]');
    if (t) t.textContent = 'New in 0.9.4: every detail, sharper';
    if (tag) { tag.textContent = 'Out now'; tag.classList.add('out'); }
  }
  $$('.catalogue em').forEach(em => {
    if (version && !since(version, em.textContent)) { em.textContent = `Coming in ${em.textContent}`; em.classList.add('soon'); }
  });

  // The same desktop in six looks: real photographs of one scene.
  const looks = {
    frosted: ['<b>Frosted.</b> Soft white glass and pastel light. Where everyone starts.', 'over pastel pebbles'],
    glass: ['<b>Glass.</b> Charcoal glass with light text, for evenings or every day.', 'in charcoal glass over deep blue shapes'],
    gel: ['<b>Gel.</b> Glossy and bright, under a summer sky.', 'with glossy blue title bars under a summer sky'],
    unix: ['<b>Unix Classic.</b> Bevelled panels on teal, after the workstations of the nineties.', 'with bevelled panels on teal'],
    gray: ['<b>Gray Classic.</b> Crisp grey bevels on lilac, after the desktops of the nineties.', 'with grey bevels on lilac'],
    mono: ['<b>Mono.</b> One bit: black, white and a checker, like the very first desktops.', 'in pure black and white'],
  };
  const hero = $('.hero[data-look]');
  if (hero) {
    const img = $('[data-desk]'), buttons = $$('.lookdock button');
    const load = k => { const i = new Image(); i.src = `img/desk-${k}.webp`; return i; };
    addEventListener('load', () => setTimeout(() => Object.keys(looks).forEach(load), 1200));
    buttons.forEach(b => b.addEventListener('click', async () => {
      const k = b.dataset.look;
      hero.dataset.look = k;
      buttons.forEach(o => o.setAttribute('aria-pressed', String(o === b)));
      $('[data-desk-desc]').innerHTML = looks[k][0];
      await load(k).decode().catch(() => {});
      if (hero.dataset.look !== k) return;
      img.src = `img/desk-${k}.webp`;
      img.alt = `The same desktop in the ${b.textContent.trim()} look: Files and a calculator, ${looks[k][1]}`;
    }));
  }

  // Taken apart: comes apart when it's seen, and together again with the button.
  const stack = $('[data-stack]');
  if (stack) {
    const button = $('[data-apart]');
    const set = apart => { stack.classList.toggle('apart', apart); $('span', button).textContent = apart ? 'Put it together' : 'Take it apart'; };
    button.hidden = false;
    button.addEventListener('click', () => set(!stack.classList.contains('apart')));
    if (!matchMedia('(prefers-reduced-motion: reduce)').matches && 'IntersectionObserver' in window) {
      const stage = $('[data-stage]');
      if (stage.getBoundingClientRect().top > innerHeight * .6) {
        set(false);
        const seen = new IntersectionObserver(es => { if (es.some(e => e.isIntersecting)) { seen.disconnect(); setTimeout(() => set(true), 350); } }, { threshold: .5 });
        seen.observe(stage);
      }
    }
    $$('.legend li').forEach(li => {
      li.addEventListener('pointerenter', () => { stack.dataset.on = li.dataset.for; });
      li.addEventListener('pointerleave', () => { delete stack.dataset.on; });
    });
  }

  // Screenshots of apps: tabs over one picture.
  const tours = {
    office: ['img/shot-office.webp', 'Documents, sheets and slides, opening Word, Excel and PowerPoint files. LibreOffice does the editing, behind walls of its own.', 'Ferrix Office’s home page with recent documents, sheets and slides'],
    pictures: ['img/shot-pictures.webp', 'Every common kind of picture, iPhone HEIC and camera raw included. Light, colour, crop and twelve looks, with no AI and no network.', 'Ferrix Pictures showing a lake photograph, with a strip of pictures below'],
    whiteboard: ['img/whiteboard.webp', 'Draw by hand, or type a diagram as text and watch it appear, linked to what you typed.', 'Whiteboard: a hand-drawn mind map of a summer trip, beside the Mermaid text it comes from'],
    paint: ['img/paint.webp', 'Layers, brushes that follow your pen, selections and filters. Tidy shapes straightens what you draw.', 'Paint with a picture of coloured pebbles open, brushes on the left, and colours and layers on the right'],
    notes: ['img/notes.webp', 'Write in Markdown and see the finished page beside it, with an outline to jump by. Plain text stays plain.', 'Notes with a packing list: the outline, the Markdown text and the finished page side by side'],
    help: ['img/shot-help.webp', 'Ask in your own words, such as “text too small” or “printer”. F1 opens it in every app.', 'Ferrix Help: the professor holding a book beside “What would you like to do?” and eight topics'],
  };
  const tabs = $$('[role=tab][data-shot]');
  const pick = (t, focus) => {
    tabs.forEach(o => { const on = o === t; o.setAttribute('aria-selected', String(on)); o.tabIndex = on ? 0 : -1; });
    const [src, text, alt] = tours[t.dataset.shot];
    const img = $('[data-tour-img]');
    img.src = src; img.alt = alt;
    $('[data-tour-text]').textContent = text;
    $('#tour-panel').setAttribute('aria-labelledby', t.id);
    if (focus) t.focus();
  };
  tabs.forEach((t, i) => {
    t.addEventListener('click', () => pick(t));
    t.addEventListener('keydown', e => {
      const n = e.key === 'ArrowRight' ? 1 : e.key === 'ArrowLeft' ? -1 : 0;
      if (n) { e.preventDefault(); pick(tabs[(i + n + tabs.length) % tabs.length], true); }
    });
  });

  // The menu on narrow screens closes when something in it is chosen.
  const menu = $('.menu');
  if (menu) {
    $$('a', menu).forEach(a => a.addEventListener('click', () => { menu.open = false; }));
    document.addEventListener('click', e => { if (menu.open && !menu.contains(e.target)) menu.open = false; });
    document.addEventListener('keydown', e => { if (e.key === 'Escape') menu.open = false; });
  }

  // ---- All features: find by word, or only a version's
  const find = $('[data-find]');
  if (find) {
    const groups = $$('.catalogue section'), chips = $$('[data-only]'), none = $('.none'), count = $('[data-count]');
    const plain = t => t.toLowerCase().normalize('NFD').replace(/[\u0300-\u036f]/g, '');
    const texts = new Map($$('.catalogue section li').map(li => [li, plain(li.textContent)]));
    const links = new Map($$('.catalogue nav a').map(a => [a.hash.slice(1), a]));
    let only = '';
    const show = () => {
      const words = plain(find.value).split(/\s+/).filter(Boolean);
      let n = 0;
      groups.forEach(g => {
        let here = 0;
        $$('li', g).forEach(li => {
          const on = (!only || li.dataset.tag === only) && words.every(w => texts.get(li).includes(w));
          li.hidden = !on; here += on;
        });
        g.hidden = !here; n += here;
        const a = links.get(g.id); if (a) { a.parentNode.hidden = !here; $('span', a).textContent = here; }
      });
      none.hidden = n > 0;
      count.textContent = `${n} feature${n === 1 ? '' : 's'}`;
    };
    $('.find').hidden = false;
    find.addEventListener('input', show);
    chips.forEach(c => c.addEventListener('click', () => {
      only = only === c.dataset.only ? '' : c.dataset.only;
      chips.forEach(o => o.setAttribute('aria-pressed', String(o.dataset.only === only)));
      show();
    }));
    if ('IntersectionObserver' in window) {
      const spy = new IntersectionObserver(es => es.forEach(e => { if (e.isIntersecting) links.forEach((a, id) => a.classList.toggle('on', id === e.target.id)); }), { rootMargin: '-20% 0px -70% 0px' });
      groups.forEach(g => spy.observe(g));
    }
  }

  // ---- The download page
  const dl = $('#dl');
  if (!dl) return;
  const status = $('[data-status]');
  const arrow = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M12 4v11m0 0 4.5-4.5M12 15l-4.5-4.5M5 20h14"/></svg>';
  const chip = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><rect x="6" y="6" width="12" height="12" rx="2"/><path d="M9 2v4m6-4v4M9 18v4m6-4v4M2 9h4m-4 6h4m12-6h4m-4 6h4"/></svg>';

  if (!rel) {
    dl.innerHTML = `<div class="wait">
      <picture><source srcset="img/professor-wait-still.webp" media="(prefers-reduced-motion: reduce)"><img src="img/professor-wait.webp" width="360" height="360" alt="The professor, waiting"></picture>
      <div class="txt">
        <h2>The first beta isn’t out yet</h2>
        <p class="muted">Ferrix and Ferrix USB Maker will be here as soon as the first public release is. To hear when, watch the project on GitHub: <b>Watch › Custom › Releases</b>.</p>
        <p class="muted">Can’t wait? Build Ferrix yourself on a Mac with Apple Silicon, from the guide in the repository.</p>
        <div class="btns"><a class="btn primary" href="${esc(repo)}">Watch on GitHub</a><a class="btn plain" href="${esc(repo)}/blob/main/docs/building.md">Build it yourself</a></div>
      </div></div>`;
    return;
  }

  status.textContent = `${rel.name}, released ${day(rel.published)}.` + (rel.stage === 'beta' ? ' A beta: things will break, so keep copies of your important files.' : rel.stage === 'rc' ? ' A release candidate: almost finished.' : '');

  // Which computer is this? userAgentData tells ARM apart on Chromium; the
  // rest is the user agent. Phones and tablets get no suggestion.
  const ua = navigator.userAgent;
  const plat = (navigator.userAgentData && navigator.userAgentData.platform) || navigator.platform || '';
  const mobile = /Android|iPhone|iPad|iPod/i.test(ua) || (navigator.userAgentData && navigator.userAgentData.mobile);
  const here = { os: '', arm: /arm|aarch64/i.test(plat + ' ' + ua) && !/Mac/i.test(plat) };
  if (!mobile) here.os = /Win/i.test(plat + ua) ? 'windows' : /Mac/i.test(plat) ? 'macos' : /Linux|X11|CrOS/i.test(plat + ua) ? 'linux' : '';

  const systems = {
    'macos-universal': ['macOS', 'Apple Silicon and Intel'],
    'windows-x64': ['Windows', 'Intel and AMD (x64)'],
    'windows-arm64': ['Windows on ARM', 'Snapdragon and other ARM PCs'],
    'linux-x86_64': ['Linux', 'Intel and AMD (x86-64)'],
    'linux-aarch64': ['Linux on ARM', 'arm64'],
  };
  const kinds = { dmg: 'Disk image', 'app.zip': 'App in a zip', setup: 'Installer', exe: 'Portable, nothing installed', AppImage: 'AppImage', deb: 'Debian or Ubuntu package' };
  const mainKind = { macos: 'dmg', windows: 'setup', linux: 'AppImage' };
  const bestSystem = () => here.os === 'macos' ? 'macos-universal' : here.os === 'windows' ? (here.arm ? 'windows-arm64' : 'windows-x64') : here.os === 'linux' ? (here.arm ? 'linux-aarch64' : 'linux-x86_64') : '';

  const render = () => {
    const um = rel.usbMaker || { files: [] };
    const best = bestSystem();
    const order = Object.keys(systems).filter(s => um.files.some(f => f.system === s)).sort((a, b) => (b === best) - (a === best));
    const mainOf = s => um.files.find(f => f.system === s && f.kind === mainKind[s.split('-')[0]]) || um.files.find(f => f.system === s);
    const umCards = order.map(s => {
      const f = mainOf(s);
      return `<a class="choice${s === best ? ' best' : ''}" href="${esc(f.url)}">${arrow}<b>${esc(systems[s][0])}</b><span>${esc(systems[s][1])} · ${esc(kinds[f.kind] || f.kind)} · ${mb(f.size)}</span>${s === best ? '<em>This computer</em>' : ''}</a>`;
    }).join('');
    const also = { dmg: 'disk image', 'app.zip': 'app in a zip', setup: 'installer', exe: 'portable, nothing installed', AppImage: 'AppImage', deb: 'Debian or Ubuntu package' };
    const sysOrder = Object.keys(systems);
    const others = um.files.filter(f => !order.some(s => mainOf(s) === f)).sort((a, b) => sysOrder.indexOf(a.system) - sysOrder.indexOf(b.system));
    const umStep = um.files.length ? `<div class="step"><span class="n">1</span><h2>Get Ferrix USB Maker</h2><div class="body">
        <p class="muted">It writes Ferrix to a USB stick. It downloads the right Ferrix for you and checks both signatures before it erases anything.${um.version ? ` Version ${esc(um.version)}.` : ''}</p>
        <div class="choices">${umCards}</div>
        ${mobile ? '<div class="note"><span>Open this page on the computer you’ll make the stick with.</span></div>' : ''}
        ${others.length ? `<p class="small muted">Also: ${others.map(f => `<a href="${esc(f.url)}">${esc(systems[f.system]?.[0] || f.system)}: ${esc(also[f.kind] || f.kind)}</a> (${mb(f.size)})`).join(' · ')}</p>` : ''}
      </div></div>` : '';

    const archNames = { 'x86-64': ['PCs', 'Intel and AMD (x86-64): most desktops and laptops'], arm64: ['ARM computers', 'arm64, starting with UEFI'] };
    const images = [...(rel.images || [])].sort((a, b) => (b.arch === 'x86-64') - (a.arch === 'x86-64'));
    const imgCards = images.map(im => {
      const [title, sub] = archNames[im.arch] || [im.arch, ''];
      const one = im.files.length === 1;
      const size = im.files.reduce((n, f) => n + f.size, 0);
      const href = one ? im.files[0].url : '#files';
      return `<a class="choice${im.arch === 'x86-64' ? ' best' : ''}" href="${esc(href)}">${chip}<b>${esc(title)}</b><span>${esc(sub)} · ${mb(size)} download${im.raw ? `, ${mb(im.raw)} on the stick` : ''}${one ? '' : ` · in ${im.files.length} parts`}</span>${im.arch === 'x86-64' ? '<em>Most people</em>' : ''}</a>`;
    }).join('');
    const imgStep = `<div class="step"><span class="n">${umStep ? 2 : 1}</span><h2>Ferrix for your computer</h2><div class="body">
        <p class="muted">${umStep ? 'USB Maker offers it, so you can skip this step. To download it yourself:' : 'Write it to a USB stick with a tool you trust:'}</p>
        <div class="choices">${imgCards}</div>
        ${images.some(im => im.files.length > 1) ? '<div class="note"><span>GitHub takes files up to 2 GB, so a larger image comes in numbered parts. Put them in one folder: USB Maker joins them as it writes.</span></div>' : ''}
      </div></div>`;

    const startStep = `<div class="step"><span class="n">${umStep ? 3 : 2}</span><h2>Start from the stick</h2><div class="body">
        <ol class="steps plain">
          <li><h3>Open the start-up menu</h3><p>Plug the stick in, and as the PC starts press <kbd>F12</kbd> (Dell, Lenovo), <kbd>F11</kbd> (MSI), <kbd>F8</kbd> (ASUS), or <kbd>F9</kbd> or <kbd>Esc</kbd> (HP).</p></li>
          <li><h3>Choose the stick</h3><p>If it’s listed twice, the entry that says UEFI. Ferrix’s own menu shows for a few seconds, then Ferrix starts.</p></li>
          <li><h3>Secure Boot?</h3><p>The first time, a blue screen asks once to trust Ferrix’s key, which is on the stick.</p></li>
        </ol>
        <div class="note"><span>On Windows, if it offers to format the stick, choose <b>Cancel</b>: Windows can’t read Ferrix’s partitions. To install, open <b>Install Ferrix</b> on Ferrix’s desktop.</span></div>
      </div></div>`;

    // Ferrix for Mac: Ferrix in a window on Apple silicon. Signed ad hoc, as
    // USB Maker is, so the first open needs Open Anyway.
    const mac = rel.mac;
    const onMac = here.os === 'macos';
    const laptop = '<svg viewBox="0 0 24 24" width="24" height="24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><rect x="5" y="5" width="14" height="10" rx="1.5"/><path d="M2.5 19h19M4 19l1.2-4h13.6l1.2 4"/></svg>';
    const macStep = mac ? `<div class="step" id="mac"><span class="n">${laptop}</span><h2>${onMac ? 'Run Ferrix as an app on this Mac' : 'Or run Ferrix as an app on a Mac'}</h2><div class="body">
        <p class="muted">Ferrix for Mac runs Ferrix in a window: no USB stick, and nothing on your Mac is changed. It downloads Ferrix the first time it opens, checks both signatures, and is ready in about a minute. For Macs with Apple silicon (M1 or newer) and macOS 14 or newer.</p>
        <div class="choices"><a class="choice${onMac ? ' best' : ''}" href="${esc(mac.url)}">${arrow}<b>Ferrix for Mac</b><span>Apple silicon · App in a zip · ${mb(mac.size)}</span>${onMac ? '<em>This Mac</em>' : ''}</a></div>
        <ol class="steps plain">
          <li><h3>Move it to Applications</h3><p>Open the zip, then drag <b>Ferrix</b> into your Applications folder.</p></li>
          <li><h3>Open it, then choose Done</h3><p>The first time, macOS says it can’t check Ferrix, because Ferrix isn’t notarised by Apple. Choose <b>Done</b>.</p></li>
          <li><h3>Open Anyway</h3><p>In <b>System Settings › Privacy &amp; Security</b>, scroll down to the line about Ferrix and choose <b>Open Anyway</b>, then enter your Mac’s password. macOS asks only this once.</p></li>
        </ol>
        <div class="note"><span>On a Mac with an Intel processor, Ferrix for Mac can’t run: use USB Maker to make a stick for a PC instead.</span></div>
      </div></div>` : '';
    $$('[data-mac-faq]').forEach(el => { el.hidden = !mac; });

    const rows = (rel.files || []).map(f => `<tr><td><a href="${esc(f.url)}"><code>${esc(f.name)}</code></a></td><td class="n">${mb(f.size)}</td></tr>`).join('');
    const files = `<details id="files"><summary>Every file in ${esc(rel.name)}</summary><div style="max-width:none">
        <div class="files"><table><thead><tr><th scope="col">File</th><th scope="col" class="n">Size</th></tr></thead><tbody>${rows}</tbody></table></div>
        <p class="small"><a href="${esc(rel.url)}">The release on GitHub</a>, with its notes · <a href="#check">checking the files</a></p>
      </div></details>`;

    dl.innerHTML = onMac ? macStep + umStep + imgStep + startStep + files : umStep + imgStep + startStep + macStep + files;
  };
  render();
  // A closer look at the processor, where the browser offers one.
  navigator.userAgentData?.getHighEntropyValues?.(['architecture']).then(v => {
    const arm = v.architecture === 'arm';
    if (arm !== here.arm && here.os !== 'macos') { here.arm = arm; render(); }
  }).catch(() => {});
  const openFiles = () => { if (location.hash === '#files') $('#files')?.setAttribute('open', ''); };
  openFiles();
  addEventListener('hashchange', openFiles);
})();
