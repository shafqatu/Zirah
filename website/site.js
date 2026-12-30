// Zirah's website: the desktop in six looks and taken apart, the list of
// features, and the download page drawn from the release data website/build.py
// puts in each page.
(() => {
  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => [...el.querySelectorAll(s)];
  const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  const data = (() => { try { return JSON.parse($('#release-data')?.textContent || 'null'); } catch { return null; } })();
  const rel = data && data.release;
  const repo = (data && data.repoUrl) || 'https://github.com/shafqatu/Zirah';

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
  // A release's own pill, date and notes link (index.html's newest release,
  // releases.html): "On its way" until that version, or a newer one, is out
  $$('[data-out]').forEach(el => {
    if (version && since(version, el.dataset.out)) { el.textContent = version === el.dataset.out ? 'Out now' : 'Out'; el.classList.remove('soon'); el.classList.add('out'); }
  });
  $$('[data-date-of]').forEach(el => { if (rel && version === el.dataset.dateOf && day(rel.published)) el.textContent = day(rel.published); });
  $$('[data-notes-of]').forEach(el => { if (version && since(version, el.dataset.notesOf)) el.hidden = false; });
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
    office: ['img/shot-office.webp', 'Documents, sheets and slides, opening Word, Excel and PowerPoint files. LibreOffice does the editing, behind walls of its own.', 'Zirah Office’s home page: templates to start from, and recent documents drawn as their first pages'],
    pictures: ['img/shot-pictures.webp', 'Every common kind of picture, iPhone HEIC and camera raw included. Light, colour, crop and eleven looks, with no network.', 'Zirah Pictures showing a picture of glass droplets, with a strip of pictures below'],
    whiteboard: ['img/whiteboard.webp', 'Draw by hand, or type a diagram as text and watch it appear, linked to what you typed.', 'Whiteboard: a mind map of a summer trip, beside the Mermaid text it comes from'],
    paint: ['img/paint.webp', 'Layers, brushes that follow your pen, selections and filters. Tidy shapes straightens what you draw.', 'Paint with a picture of coloured pebbles open, brushes on the left, and colours and layers on the right'],
    notes: ['img/notes.webp', 'Write in Markdown and see the finished page beside it, with an outline to jump by. Plain text stays plain.', 'Notes with a packing list: the outline, the Markdown text and the finished page side by side'],
    doctor: ['img/shot-doctor.webp', 'A check-up of speed, start-up, space, safety, disks, updates and the internet. No score: what is worth a look comes first, then what is fine.', 'Zirah Doctor after a check-up: “1 thing is worth a look”, no backup yet with Set up Backup, and 17 things that are fine as they are'],
    help: ['img/shot-help.webp', 'Ask in your own words, such as “text too small” or “printer”. F1 opens it in Zirah’s apps.', 'Zirah Help: the professor holding a book beside “What would you like to do?” and eight topics'],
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

  // ---- The download page: Zirah itself first, then what fits this computer
  const dl = $('#dl');
  if (!dl) return;
  const status = $('[data-status]');
  const arrow = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 4v11m0 0 4.5-4.5M12 15l-4.5-4.5M5 20h14"/></svg>';

  // The commands for one system at a time, and a button that copies them.
  const seg = $$('.seg [role=tab]');
  const choose = (t, focus) => {
    seg.forEach(o => { const on = o === t; o.setAttribute('aria-selected', String(on)); o.tabIndex = on ? 0 : -1; $('#' + o.getAttribute('aria-controls')).hidden = !on; });
    if (focus) t.focus();
  };
  seg.forEach((t, i) => {
    t.addEventListener('click', () => choose(t));
    t.addEventListener('keydown', e => {
      const d = { ArrowRight: 1, ArrowLeft: -1 }[e.key];
      if (d) { e.preventDefault(); choose(seg[(i + d + seg.length) % seg.length], true); }
    });
  });
  if (navigator.clipboard) $$('#check pre').forEach(pre => {
    const b = document.createElement('button');
    b.type = 'button'; b.className = 'copy'; b.textContent = 'Copy';
    b.addEventListener('click', () => navigator.clipboard.writeText($('code', pre).textContent).then(() => { b.textContent = 'Copied'; setTimeout(() => { b.textContent = 'Copy'; }, 1800); }, () => {}));
    const box = document.createElement('div'); box.className = 'cmd'; pre.replaceWith(box); box.append(pre, b);
  });

  if (!rel) {
    dl.innerHTML = `<div class="wait">
      <picture><source srcset="img/professor-wait-still.webp" media="(prefers-reduced-motion: reduce)"><img src="img/professor-wait.webp" width="360" height="360" alt="The professor, waiting"></picture>
      <div class="txt">
        <h2>Zirah is on its way</h2>
        <p class="muted">Zirah and Zirah USB Maker will be here as soon as the next beta is out. To hear when, watch the project on GitHub: <b>Watch › Custom › Releases</b>.</p>
        <p class="muted">Can’t wait? Build Zirah yourself on a Mac with Apple Silicon, from the guide in the repository.</p>
        <div class="btns"><a class="btn primary" href="${esc(repo)}">Watch on GitHub</a><a class="btn plain" href="${esc(repo)}/blob/main/docs/building.md">Build it yourself</a></div>
      </div></div>`;
    return;
  }

  status.textContent = `${rel.name}, released ${day(rel.published)}.` + (rel.stage === 'beta' ? ' A beta: things will break, so keep copies of your important files.' : rel.stage === 'rc' ? ' A release candidate: almost finished.' : '');

  // Which computer is this? userAgentData tells ARM apart on Chromium; the
  // rest is the user agent. Phones and tablets get no suggestion.
  const ua = navigator.userAgent;
  const plat = (navigator.userAgentData && navigator.userAgentData.platform) || navigator.platform || '';
  const mobile = /Android|iPhone|iPad|iPod/i.test(ua) || (navigator.userAgentData && navigator.userAgentData.mobile) || (/Mac/i.test(plat) && navigator.maxTouchPoints > 1);
  const here = { os: '', arm: /arm|aarch64/i.test(plat + ' ' + ua) && !/Mac/i.test(plat) };
  if (!mobile) here.os = /Win/i.test(plat + ua) ? 'windows' : /Mac/i.test(plat) ? 'macos' : /Linux|X11|CrOS/i.test(plat + ua) ? 'linux' : '';

  // USB Maker: one line for each system, its usual download first
  const systems = {
    'windows-x64': ['Windows', 'Intel and AMD', { setup: 'Installer', exe: 'Portable' }],
    'windows-arm64': ['Windows on ARM', 'Snapdragon and others', { setup: 'Installer', exe: 'Portable' }],
    'macos-universal': ['macOS', 'Apple chips and Intel', { dmg: 'Disk image', 'app.zip': 'Zip' }],
    'linux-x86_64': ['Linux', 'Intel and AMD', { AppImage: 'AppImage', deb: '.deb' }],
    'linux-aarch64': ['Linux on ARM', 'arm64', { AppImage: 'AppImage', deb: '.deb' }],
  };
  const bestSystem = () => here.os === 'macos' ? 'macos-universal' : here.os === 'windows' ? (here.arm ? 'windows-arm64' : 'windows-x64') : here.os === 'linux' ? (here.arm ? 'linux-aarch64' : 'linux-x86_64') : '';
  const opens = {
    windows: 'If Windows says it protected your PC, choose <b>More info › Run anyway</b>. If it offers to format the stick afterwards, choose <b>Cancel</b>: it can’t read Zirah’s partitions.',
    macos: 'The first time, macOS says it can’t check USB Maker. Open <b>System Settings › Privacy &amp; Security</b> and choose <b>Open Anyway</b>.',
    linux: 'For the AppImage, allow it to run first: <code>chmod +x Zirah-USB-Maker-*.AppImage</code>',
  };
  const systemName = { windows: 'Windows', macos: 'macOS', linux: 'Linux' };

  const arches = {
    'x86-64': ['PCs with Intel or AMD', 'Nearly every desktop and laptop PC.', 'frosted'],
    arm64: ['ARM computers', 'Those that start with UEFI. So far tested only in virtual machines.', 'gel'],
  };
  const images = [...(rel.images || [])].sort((a, b) => (b.arch === 'x86-64') - (a.arch === 'x86-64'));
  const um = rel.usbMaker || { files: [] };
  const mac = rel.mac;
  // From 0.9.12 the download is an .iso: a stick, a virtual machine's DVD or a disc
  const iso = images.some(im => im.iso);

  const render = () => {
    const best = bestSystem();
    const mine = here.os === 'windows' || here.os === 'linux' ? (here.arm ? 'arm64' : 'x86-64') : '';
    const card = im => {
      const [title, sub, look] = arches[im.arch] || [im.arch, '', 'frosted'];
      const size = im.files.reduce((n, f) => n + f.size, 0), one = im.files.length === 1;
      const badge = im.arch === mine ? 'This computer' : im.arch === 'x86-64' && mine !== 'arm64' ? 'Most people' : '';
      const f = im.files[0];
      // The .iso: its first address, and the other place it's in beneath it
      const get = im.iso ? `<a class="btn primary big" data-get href="${esc(f.url)}">${arrow}Download ${esc(im.arch)}<span>${mb(f.size)}</span></a>`
          + (im.also ? `<p class="also"><a data-get href="${esc(im.also.url)}">or from ${esc(im.also.from)}</a></p>` : '')
          + `<p class="file"><code>${esc(f.name)}</code><span>${mb(f.size)}, also a DVD</span>${f.from === 'SourceForge' ? `<span>From SourceForge${f.size >= 2 ** 31 ? ', as it’s too big for GitHub' : ''}</span>` : ''}</p>`
        : (one ? `<a class="btn primary big" data-get href="${esc(f.url)}">${arrow}Download ${esc(im.arch)}<span>${mb(size)}</span></a>`
          : `<div class="btns">${im.files.map((p, i) => `<a class="btn primary" data-get href="${esc(p.url)}">${arrow}Part ${i + 1} of ${im.files.length}<span>${mb(p.size)}</span></a>`).join('')}</div>`)
          + `<p class="file"><code>${esc(one ? f.name : f.name.replace(/\.\d+$/, ''))}</code>${im.raw ? `<span>${mb(im.raw)} on the stick</span>` : ''}${one ? '' : '<span>Put all parts in one folder: USB Maker joins them.</span>'}</p>`;
      return `<article class="get ${im.arch === 'arm64' ? 'arm' : 'pc'}">
        <div class="what"><p class="arch">${esc(im.arch)}${badge ? `<em>${badge}</em>` : ''}</p><h2>${esc(title)}</h2><p>${esc(sub)}</p></div>
        <div class="lap" aria-hidden="true"><img src="img/desk-${look}.webp" alt="" width="2000" height="1250"></div>
        ${get}
      </article>`;
    };

    // What fits the computer this page is open on
    const umBest = best && um.files.find(f => f.system === best && f.kind === Object.keys(systems[best][2])[0]);
    const tips = [];
    if (here.os === 'macos' && mac) tips.push(['On this Mac?', 'Zirah for Mac runs Zirah in a window, with no USB stick.', mac, 'Zirah for Mac']);
    if (umBest) tips.push([here.os === 'macos' ? 'Making a stick for a PC?' : 'The easy way', 'USB Maker downloads Zirah, checks it and writes the stick.', umBest, `USB Maker for ${systemName[here.os]}`]);
    const tip = mobile
      ? '<div class="tips"><div><p><b>On a phone or tablet?</b>Open this page on the computer you’ll make the stick with.</p><button type="button" class="btn plain" data-share>Share the link</button></div></div>'
      : tips.length ? `<div class="tips">${tips.map(([head, text, f, name]) => `<div><p><b>${head}</b>${text}</p><a class="btn plain" href="${esc(f.url)}">${arrow}${esc(name)}<span>${mb(f.size)}</span></a></div>`).join('')}</div>` : '';

    dl.innerHTML = `<div class="gets">${images.map(card).join('')}</div><p class="going" role="status" hidden>Your download is starting. Next: <a href="#usb">put it on a USB stick</a>${iso ? ', or <a href="#vm">use it in a virtual machine</a>' : ''}</p>${tip}`;
    const going = $('.going', dl);
    $$('[data-get]', dl).forEach(a => a.addEventListener('click', () => { going.hidden = false; }));
    const share = $('[data-share]', dl);
    if (share) share.addEventListener('click', () => {
      const url = location.href.split('#')[0];
      if (navigator.share) navigator.share({ title: document.title, url }).catch(() => {});
      else if (navigator.clipboard) navigator.clipboard.writeText(url).then(() => { share.textContent = 'Link copied'; }, () => {});
    });

    const lines = Object.keys(systems).filter(k => um.files.some(f => f.system === k)).map(k => {
      const [name, sub, kinds] = systems[k];
      const files = Object.keys(kinds).map(kind => um.files.find(f => f.system === k && f.kind === kind)).filter(Boolean);
      return `<li${k === best ? ' class="best"' : ''}><p><b>${name}${k === best ? '<em>This computer</em>' : ''}</b>${sub}</p><div>${files.map((f, i) => `<a class="${i ? 'alt' : 'btn plain'}" href="${esc(f.url)}" aria-label="USB Maker for ${name}, ${sub}: ${kinds[f.kind]}, ${mb(f.size)}">${i ? '' : arrow}${kinds[f.kind]}<span>${mb(f.size)}</span></a>`).join('')}</div></li>`;
    });
    $('[data-um]').hidden = $('[data-first]').hidden = !lines.length;
    $('[data-um]').innerHTML = `<h3>Zirah USB Maker${um.version ? ` <small>${esc(um.version)}</small>` : ''}</h3><ul>${lines.join('')}</ul>`;
    const first = here.os ? [here.os] : Object.keys(opens);
    $('[data-first]').innerHTML = `<div class="note"><span>${first.map(k => (here.os ? '' : `<b>${systemName[k]}:</b> `) + opens[k]).join('<br>')}</span></div>`;
  };
  render();

  // The rest of the page, once: the Mac, the signed list and every file
  $$('[data-release]').forEach(el => { el.hidden = false; });
  $$('[data-mac-faq]').forEach(el => { el.hidden = !mac; });
  // What only an .iso can do (0.9.12 on), and what was said before it
  $$('[data-iso]').forEach(el => { el.hidden = !iso; });
  $$('[data-raw]').forEach(el => { el.hidden = iso; });
  if (mac) $('[data-mac]').innerHTML = `<a class="btn primary big" href="${esc(mac.url)}">${arrow}Zirah for Mac<span>${mb(mac.size)}</span></a>`;
  // Zirah Remote: the same lines as USB Maker's, once it has a release (remote-v...)
  const rm = rel.remote || { files: [] };
  const rmLines = Object.keys(systems).filter(k => rm.files.some(f => f.system === k)).map(k => {
    const [name, sub, kinds] = systems[k], best = bestSystem();
    const files = Object.keys(kinds).map(kind => rm.files.find(f => f.system === k && f.kind === kind)).filter(Boolean);
    return `<li${k === best ? ' class="best"' : ''}><p><b>${name}${k === best ? '<em>This computer</em>' : ''}</b>${sub}</p><div>${files.map((f, i) => `<a class="${i ? 'alt' : 'btn plain'}" href="${esc(f.url)}" aria-label="Zirah Remote for ${name}, ${sub}: ${kinds[f.kind]}, ${mb(f.size)}">${i ? '' : arrow}${kinds[f.kind]}<span>${mb(f.size)}</span></a>`).join('')}</div></li>`;
  });
  $$('[data-remote-faq]').forEach(el => { el.hidden = !rmLines.length; });
  if (rmLines.length) $('[data-rm]').innerHTML = `<h3>Zirah Remote${rm.version ? ` <small>${esc(rm.version)}</small>` : ''}</h3><ul>${rmLines.join('')}</ul>`;
  const sums = [['SHA256SUMS', 'A fingerprint of every file'], ['SHA256SUMS.gpg', 'Signature, GnuPG'], ['SHA256SUMS.mldsa', 'Signature, post-quantum']];
  const listed = sums.map(([n, t]) => [(rel.files || []).find(f => f.name === n), t]).filter(x => x[0]);
  if (listed.length) $('[data-sums]').innerHTML = listed.map(([f, t]) => `<li><a href="${esc(f.url)}"><code>${esc(f.name)}</code></a><span>${t}</span></li>`).join('');
  if (images[0]) $$('[data-image]').forEach(el => { el.textContent = images[0].files[0].name; });
  if (here.os) choose($('#c-' + here.os));
  // With a mirror, each file says where it's from, and where else it is
  const from = !!rel.mirror;
  $('[data-files]').innerHTML = `<details id="files"><summary>Every file in ${esc(rel.name)}</summary><div style="max-width:none">
      <div class="files"><table><thead><tr><th scope="col">File</th><th scope="col" class="n">Size</th>${from ? '<th scope="col">From</th>' : ''}</tr></thead><tbody>${(rel.files || []).map(f => `<tr><td><a href="${esc(f.url)}"><code>${esc(f.name)}</code></a></td><td class="n">${mb(f.size)}</td>${from ? `<td>${esc(f.from || '')}${f.mirror ? `, or <a href="${esc(f.mirror)}">SourceForge</a>` : ''}</td>` : ''}</tr>`).join('')}</tbody></table></div>
      <p class="small"><a href="${esc(rel.url)}">The release on GitHub</a>, with its notes${from ? `. Mirror: <a href="${esc(rel.mirror)}">SourceForge</a>` : ''}</p>
    </div></details>`;

  // A closer look at the processor, where the browser offers one.
  navigator.userAgentData?.getHighEntropyValues?.(['architecture']).then(v => {
    const arm = v.architecture === 'arm';
    if (arm !== here.arm && here.os !== 'macos') { here.arm = arm; render(); }
  }).catch(() => {});

  // A link to something folded up opens it; the page was filled in after it loaded.
  const unfold = () => {
    const el = location.hash.length > 1 && document.getElementById(location.hash.slice(1));
    if (!el) return;
    if (el.tagName === 'DETAILS') el.open = true;
    el.scrollIntoView();
  };
  unfold();
  addEventListener('hashchange', unfold);
  $$('a[href="#files"], a[href="#blue"]').forEach(a => a.addEventListener('click', () => { const d = $(a.getAttribute('href')); if (d) d.open = true; }));
})();
