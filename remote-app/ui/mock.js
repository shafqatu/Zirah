// A stand-in for the Rust side and a Zirah, used when ui/index.html is opened
// in an ordinary browser (to look at every page in every look), or in the app
// with ZIRAH_REMOTE_MOCK set (its value is the options below). The live
// picture is real: a made-up Zirah desktop drawn here, encoded to H.264 with
// WebCodecs' VideoEncoder where the browser has one, plus exact tiles (PNG)
// when it stands still, so the page's decoder and tile layer run for real.
//
//   index.html?theme=Glass&computer=Windows&go=Live
//   go=  Zirahs (the start) · Find · Numbers · Checking · Words · Paired ·
//        Reaching · SignIn · Wrong · Waiting · Live · Panel · Ended · NoCodec ·
//        KeyChanged · NoAnswer · Reconnecting (the Zirah starting its
//        security service again: the calm bar, then back by itself)
//   &empty=1 nothing paired yet · &none=1 nothing found on this network ·
//   &see=1 see only · &slow=1 a slow, lossy line · &path=tcp, relay or
//   relay-tcp the way the line went · &off=print,send what the Zirah's rules
//   keep off (the Live page's go, and the first Zirah's card)
'use strict';
window.ZirahMock = (function () {
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const never = () => new Promise(() => {});

  function api(options) {
    const q = new URLSearchParams(options != null ? options : location.search);
    const go = q.get('go') || 'Zirahs';
    const now = Math.floor(Date.now() / 1000);
    const computer = q.get('computer') || 'macOS';
    let zirahs = q.get('empty') ? [] : [
      { id: 'a1b2c3d4e5f60718', name: 'Alex’s Zirah', system: 'zirah', look: 'glass', address: '192.168.1.20:4741', may: 'use', pairedAt: now - 86400 * 20, lastSeen: now - 7200, print: '3F9A 0C1E 77B2 D45E', fromZirah: 'ask', rulesOff: q.get('off') ? q.get('off').split(',') : [] },
      { id: '0b1c2d3e4f5a6b7c', name: 'Studio', system: 'zirah', look: 'gel', address: 'studio.local:4741', may: 'use', pairedAt: now - 86400 * 60, lastSeen: now - 86400 * 3, print: '9C04 E1AA 5B3D 0F72', fromZirah: 'always', rulesOff: [] },
      { id: '9e8d7c6b5a4f3e2d', name: 'Workshop', system: 'zirah', look: 'unix', address: '10.0.0.7:4741', may: 'see', pairedAt: now - 86400 * 120, lastSeen: now - 86400 * 40, print: '44D1 8E0B C3F6 2A97' }
    ];
    const found = () => [
      { name: 'Alex’s Zirah', id: 'a1b2c3d4e5f60718', port: 4741, address: '192.168.1.20:4741', addresses: ['192.168.1.20'], saved: zirahs.some((z) => z.id === 'a1b2c3d4e5f60718') ? 'a1b2c3d4e5f60718' : null, savedName: 'Alex’s Zirah', look: 'glass' },
      { name: 'Living Room', id: 'ffee00112233aabb', port: 4741, address: '192.168.1.34:4741', addresses: ['192.168.1.34', 'fe80::1c2:3ff:fe44:5566'], saved: null, look: 'frosted' }
    ];
    const failures = {
      'key-changed': { code: 'key-changed', message: 'This isn’t the Zirah you paired with', detail: 'Its keys aren’t the ones kept when you paired, so someone may be in between. Nothing was sent to it. If the Zirah was set up again, forget it here and pair again.' },
      'no-answer': { code: 'no-answer', message: 'The Zirah didn’t answer', detail: 'It may be off or asleep, Zirah Remote may be off on it (Control Panel › Remote access; Sharing on older Zirahs), or this network can’t reach it: it needs UDP port 4741, or TCP port 443 where UDP is blocked. From outside the Zirah’s own network, the router in front of the Zirah must pass one of those ports to it, or the Zirah can be reached through a relay its company runs (Control Panel › Remote access › Reach it through).' },
      'not-paired': { code: 'not-paired', message: 'The Zirah doesn’t know this computer any more', detail: 'It was forgotten on the Zirah, or not used for six months, or its knock secret is gone there or here. Forget it on the Zirah first, then forget it here and pair again.' }
    };
    let channel = null;
    let live = null;
    let triedWrong = false;
    const send = (obj) => {
      if (!channel || !channel.onmessage) return;
      const text = new TextEncoder().encode(JSON.stringify(obj));
      const b = new Uint8Array(1 + text.length);
      b[0] = 16;
      b.set(text, 1);
      channel.onmessage(b.buffer);
    };
    window.__mockInput = [];

    const handlers = {
      app_info: () => ({
        version: '0.1.1', computer, theme: q.get('theme') || 'Frosted',
        name: computer === 'Windows' ? 'ALEX-PC' : computer === 'Linux' ? 'alex-laptop' : 'Alex’s MacBook Air',
        print: '1A2B 3C4D 5E6F 7A8B', protocol: 1, crypto: 'stand-in', mock: null
      }),
      set_theme: () => null,
      // ?update=1 (replace), dmg, deb, fail: a newer version to look at
      update_check: () => {
        const u = q.get('update');
        if (!u) return null;
        const way = computer === 'Windows' ? 'installer' : u === 'dmg' || u === 'deb' ? 'open' : 'replace';
        const sys = computer === 'Windows' ? 'windows-x64' : computer === 'Linux' ? 'linux-x86_64' : 'macos-universal';
        const ext = computer === 'Windows' ? '-setup.exe' : computer === 'Linux' ? (u === 'deb' ? '.deb' : '.AppImage') : (u === 'dmg' ? '.dmg' : '.app.zip');
        return { version: '0.1.1', tag: 'remote-v0.1.1', file: `Zirah-Remote-0.1.1-${sys}${ext}`, sha256: 'ab'.repeat(32), way };
      },
      update_install: async () => {
        await wait(2500);
        if (q.get('update') === 'fail') throw { code: 'update', message: 'The update wasn’t installed', detail: 'Zirah-Remote-0.1.1-macos-universal.app.zip isn’t the file Zirah signed, so it isn’t used' };
        const o = handlers.update_check();
        return { way: o.way, version: '0.1.1', saved: o.way === 'open' ? '~/Downloads/' + o.file : null };
      },
      list_zirahs: () => zirahs.slice(),
      forget: ({ id }) => {
        zirahs = zirahs.filter((z) => z.id !== id);
      },
      set_from_zirah: ({ id, choice }) => {
        const z = zirahs.find((x) => x.id === id);
        if (!z) throw 'That Zirah isn’t paired with this computer.';
        z.fromZirah = ['ask', 'always', 'never'].includes(choice) ? choice : 'ask';
        return null;
      },
      find_zirahs: async () => {
        await wait(go === 'Find' ? 60000 : 1500);
        return q.get('none') ? [] : found();
      },
      pair_start: async ({ address, code }) => {
        if (go === 'Checking') return never();
        await wait(900);
        if (code === '000000') throw { code: 'numbers', message: 'Those aren’t the numbers the Zirah shows', detail: 'Check them and try again. After three wrong tries the Zirah stops taking them, and you open Pair an app there again for new ones.' };
        return { words: ['honey', 'sandal', 'pebble', 'bridge'], name: 'Living Room', system: 'zirah', look: 'frosted', address, group: 'X25519MLKEM768', cipher: 'AES-256-GCM', print: 'B70E 5D21 9A3C 64F8' };
      },
      pair_wait: async () => {
        if (go === 'Words') return never();
        await wait(go === 'Paired' ? 300 : 5000);
        const z = { id: 'ffee00112233aabb', name: 'Living Room', system: 'zirah', look: 'frosted', address: '192.168.1.34:4741', may: 'use', pairedAt: now, lastSeen: now, print: 'B70E 5D21 9A3C 64F8' };
        zirahs = [z, ...zirahs.filter((x) => x.id !== z.id)];
        return z;
      },
      pair_cancel: () => null,
      connect: async ({ id, events }) => {
        channel = events;
        if (go === 'Reaching') return never();
        await wait(700);
        const z = zirahs.find((x) => x.id === id);
        const err = go === 'KeyChanged' ? 'key-changed' : go === 'NoAnswer' ? 'no-answer' : q.get('error');
        if (err) throw failures[err] || failures['no-answer'];
        live = { z };
        // (&path=relay or relay-tcp: through the Zirah's relay)
        const path = q.get('path') || 'udp';
        const relay = path.startsWith('relay') ? 'relay.example.com' : '';
        return { id, name: z.name, system: 'zirah', look: z.look, address: relay ? '203.0.113.5:443' : z.address, group: 'X25519MLKEM768', cipher: 'AES-256-GCM', signature: 'ML-DSA-65', print: z.print, path, relay };
      },
      sign_in: async ({ password }) => {
        await wait(500);
        if (password === 'wrong' || (go === 'Wrong' && !triedWrong)) {
          triedWrong = true;
          send({ type: 'signIn', ok: false, left: 2, why: '' });
          return;
        }
        send({ type: 'signIn', ok: true, left: 3, why: '' });
        if (go === 'Waiting' || q.get('ask')) {
          await wait(250);
          send({ type: 'waiting', seconds: 30 });
          if (go === 'Waiting') return;
          await wait(3000);
        }
        startLive(live && live.z);
      },
      input: ({ events }) => {
        window.__mockInput.push(...events);
        if (window.__mockInput.length > 5000) window.__mockInput.splice(0, 2500);
        // (?screens=2: a Zirah with two; SHOW answered as the Zirah does)
        for (const e of events) {
          if (e.t === 'show' && mockScreens()) send({ type: 'screens', screens: mockScreens(), shown: e.feeds });
        }
      },
      full_screens: () => null,
      // (a test window may give the page its own computer's: out/zrkeys-0914)
      key_table: () => window.__mockKeyTable || null,
      clipboard_to_zirah: () => null,
      files_stop: () => { window.__mockFilesStopped = true; },
      incoming_stop: ({ n }) => { window.__mockIncomingStopped = n; },
      incoming_accept: ({ n }) => { window.__mockIncomingAccepted = n; },
      incoming_show: ({ n }) => { window.__mockIncomingShown = n; },
      print_now: ({ n }) => { window.__mockPrinted = n; },
      print_dismiss: ({ n }) => { window.__mockPrintDismissed = n; },
      // The sound (sound.js): what the page can do; the microphone asked for
      // and on after a moment (&nomic=1: the stand-in Zirah is locked); its packets counted
      webview_can: () => null,
      ask_mic: ({ on, zirah }) => {
        if (!zirah || !live) return;
        setTimeout(() => send(on && q.get('nomic') ? { type: 'mic', on: false, why: 'locked' } : { type: 'mic', on, why: 'asked' }), 400);
      },
      mic_packet: () => { window.__mockMic = (window.__mockMic || 0) + 1; },
      // (for work: the stand-in has no system to take shortcuts from)
      capture_keys: ({ on }) => (on ? 'none' : 'none'),
      disconnect: () => stopLive()
    };

    // -------------------------------------------------------- the made-up Zirah
    const W = 1440, H = 900;
    // (?screens=N: that many screens, the first this size, the others 1280 × 800)
    function mockScreens() {
      const n = Math.min(Number(q.get('screens')) | 0, 4);
      return n > 1 ? Array.from({ length: n }, (_, i) => (i ? { width: 1280, height: 800 } : { width: W, height: H })) : null;
    }
    function scene(ctx, t, win) {
      const g = ctx.createLinearGradient(0, 0, W, H);
      g.addColorStop(0, '#0B3B66');
      g.addColorStop(0.55, '#1D4E89');
      g.addColorStop(1, '#0E2747');
      ctx.fillStyle = g;
      ctx.fillRect(0, 0, W, H);
      for (let i = 0; i < 5; i++) {
        ctx.fillStyle = `rgba(56,189,248,${0.06 + i * 0.02})`;
        ctx.beginPath();
        ctx.arc(200 + i * 260, 640 - i * 70, 260 - i * 30, 0, Math.PI * 2);
        ctx.fill();
      }
      // the top bar
      ctx.fillStyle = 'rgba(15,30,55,0.72)';
      ctx.fillRect(0, 0, W, 34);
      ctx.fillStyle = '#FFFFFF';
      ctx.font = '600 15px Inter, system-ui, sans-serif';
      ctx.fillText('Zirah', 46, 23);
      ctx.fillStyle = '#60A5FA';
      ctx.beginPath();
      ctx.arc(24, 17, 9, 0, Math.PI * 2);
      ctx.fill();
      const d = new Date();
      ctx.fillStyle = '#FFFFFF';
      ctx.font = '500 14px Inter, system-ui, sans-serif';
      const clock = d.toTimeString().slice(0, 8);
      ctx.fillText(clock, W - 92, 23);
      // a Files window, still
      box(ctx, 110, 90, 640, 430, 'Files — Documents');
      ctx.font = '13.5px Inter, system-ui, sans-serif';
      const names = ['Budget 2027.ods', 'Garden plan.fxboard', 'Letters', 'Photos from the lake', 'Recipes.md', 'Taxes', 'Trip to the coast.pdf', 'Zirah notes.md'];
      names.forEach((n, i) => {
        ctx.fillStyle = i % 2 ? 'rgba(255,255,255,0.0)' : 'rgba(255,255,255,0.05)';
        ctx.fillRect(112, 140 + i * 40, 636, 40);
        ctx.fillStyle = '#93C5FD';
        ctx.fillRect(132, 150 + i * 40, 20, 18);
        ctx.fillStyle = '#E2E8F0';
        ctx.fillText(n, 166, 164 + i * 40);
        ctx.fillStyle = 'rgba(226,232,240,0.6)';
        ctx.fillText(`${(i * 37 + 12) % 900} KB`, 640, 164 + i * 40);
      });
      // a Notes window that moves
      box(ctx, win.x, win.y, win.w, win.h, 'Notes');
      ctx.fillStyle = '#F8FAFC';
      ctx.fillRect(win.x + 2, win.y + 34, win.w - 4, win.h - 36);
      ctx.fillStyle = '#0F172A';
      ctx.font = '15px Inter, system-ui, sans-serif';
      ['Sharp text once it stands still:', 'the Zirah sends it exactly (PNG),', 'over the H.264 picture.', '', 'Frame ' + t].forEach((l, i) => ctx.fillText(l, win.x + 18, win.y + 66 + i * 24));
      // the dock
      ctx.fillStyle = 'rgba(15,30,55,0.6)';
      round(ctx, W / 2 - 230, H - 74, 460, 60, 16);
      ctx.fill();
      for (let i = 0; i < 7; i++) {
        ctx.fillStyle = ['#3B82F6', '#22C55E', '#F59E0B', '#EF4444', '#A855F7', '#14B8A6', '#64748B'][i];
        round(ctx, W / 2 - 205 + i * 60, H - 64, 44, 40, 10);
        ctx.fill();
      }
      return { clock: { x: W - 100, y: 0, w: 100, h: 34 } };
    }
    function round(ctx, x, y, w, h, r) {
      ctx.beginPath();
      ctx.moveTo(x + r, y);
      ctx.arcTo(x + w, y, x + w, y + h, r);
      ctx.arcTo(x + w, y + h, x, y + h, r);
      ctx.arcTo(x, y + h, x, y, r);
      ctx.arcTo(x, y, x + w, y, r);
      ctx.closePath();
    }
    function box(ctx, x, y, w, h, name) {
      ctx.fillStyle = 'rgba(0,0,0,0.35)';
      round(ctx, x + 4, y + 10, w, h, 10);
      ctx.fill();
      ctx.fillStyle = 'rgba(17,30,52,0.94)';
      round(ctx, x, y, w, h, 10);
      ctx.fill();
      ctx.fillStyle = '#E2E8F0';
      ctx.font = '600 13px Inter, system-ui, sans-serif';
      ctx.fillText(name, x + 18, y + 22);
      ['#EF4444', '#F59E0B', '#22C55E'].forEach((col, i) => {
        ctx.fillStyle = col;
        ctx.beginPath();
        ctx.arc(x + w - 70 + i * 20, y + 17, 6, 0, Math.PI * 2);
        ctx.fill();
      });
    }
    const union = (a, b) => {
      const x = Math.max(0, Math.min(a.x, b.x) - 16), y = Math.max(0, Math.min(a.y, b.y) - 16);
      const r = Math.min(W, Math.max(a.x + a.w, b.x + b.w) + 16), bt = Math.min(H, Math.max(a.y + a.h, b.y + b.h) + 22);
      return { x, y, w: r - x, h: bt - y };
    };

    function frameMsg(n, key, rects, data) {
      const b = new Uint8Array(8 + rects.length * 8 + data.byteLength);
      const dv = new DataView(b.buffer);
      b[0] = 1;
      dv.setUint32(1, n);
      b[5] = key ? 1 : 0;
      dv.setUint16(6, rects.length);
      rects.forEach((r, i) => {
        dv.setUint16(8 + i * 8, r.x);
        dv.setUint16(10 + i * 8, r.y);
        dv.setUint16(12 + i * 8, r.w);
        dv.setUint16(14 + i * 8, r.h);
      });
      b.set(new Uint8Array(data), 8 + rects.length * 8);
      return b;
    }
    async function tilesMsg(canvas, after, rects) {
      const parts = [];
      for (const r of rects) {
        const c = new OffscreenCanvas(r.w, r.h);
        c.getContext('2d').drawImage(canvas, r.x, r.y, r.w, r.h, 0, 0, r.w, r.h);
        const png = new Uint8Array(await (await c.convertToBlob({ type: 'image/png' })).arrayBuffer());
        parts.push({ r, png });
      }
      const len = 7 + parts.reduce((s, p) => s + 12 + p.png.length, 0);
      const b = new Uint8Array(len);
      const dv = new DataView(b.buffer);
      b[0] = 2;
      dv.setUint32(1, after);
      dv.setUint16(5, parts.length);
      let o = 7;
      for (const { r, png } of parts) {
        dv.setUint16(o, r.x); dv.setUint16(o + 2, r.y); dv.setUint16(o + 4, r.w); dv.setUint16(o + 6, r.h);
        dv.setUint32(o + 8, png.length);
        b.set(png, o + 12);
        o += 12 + png.length;
      }
      return b;
    }

    async function startLive(z) {
      stopLive();
      const L = (live = { ...(live || {}), z, on: true, n: 0, timers: [] });
      const see = (z && z.may === 'see') || q.get('see');
      if (go === 'NoCodec') {
        delete window.VideoDecoder;
      }
      let codec = null;
      if (typeof VideoEncoder === 'function') {
        for (const c of ['avc1.42E028', 'avc1.4D0028', 'avc1.640028']) {
          try {
            const s = await VideoEncoder.isConfigSupported({ codec: c, width: W, height: H, bitrate: 6e6, framerate: 30, latencyMode: 'realtime', avc: { format: 'annexb' } });
            if (s.supported) { codec = c; break; }
          } catch (e) { /* next */ }
        }
      }
      send({ type: 'go', can: see ? 'see' : 'use', width: W, height: H, codec: codec || 'avc1.640033', encoder: codec ? 'stand-in H.264 (this browser’s encoder)' : 'stand-in (no encoder here: exact tiles only)',
             desk: ['layout', 'text', 'power', 'sound', 'mic', 'pictures', 'files'], off: q.get('off') ? q.get('off').split(',') : [], screens: !!mockScreens() });
      if (!see) setTimeout(() => send({ type: 'layout', layout: 'fr', variant: 'mac', ok: true, name: 'French' }), 600);
      if (mockScreens()) send({ type: 'screens', screens: mockScreens(), shown: [0] });
      const canvas = new OffscreenCanvas(W, H);
      const ctx = canvas.getContext('2d');
      const pending = new Map();
      let enc = null;
      if (codec) {
        enc = new VideoEncoder({
          output: (chunk) => {
            const p = pending.get(chunk.timestamp);
            pending.delete(chunk.timestamp);
            const data = new ArrayBuffer(chunk.byteLength);
            chunk.copyTo(data);
            if (L.on && channel) channel.onmessage(frameMsg(p.n, chunk.type === 'key', p.rects, data).buffer);
          },
          error: (e) => console.warn('stand-in encoder:', e)
        });
        enc.configure({ codec, width: W, height: H, bitrate: 6e6, framerate: 30, latencyMode: 'realtime', avc: { format: 'annexb' } });
      }
      let win = { x: 760, y: 150, w: 420, h: 260 };
      let lastClock = '';
      let stillSince = 0, tilesSent = false, changedSinceTiles = { x: 0, y: 0, w: W, h: H };
      const t0 = performance.now();
      const tick = async () => {
        if (!L.on) return;
        const t = (performance.now() - t0) / 1000;
        const moving = t % 5 < 3;
        const old = { ...win };
        if (moving) {
          win = { ...win, x: Math.round(760 + Math.sin(t * 1.3) * 200), y: Math.round(170 + Math.cos(t * 1.7) * 110) };
        }
        L.n++;
        const marks = scene(ctx, L.n, win);
        const clock = new Date().toTimeString().slice(0, 8);
        const rects = [];
        if (L.n === 1) rects.push({ x: 0, y: 0, w: W, h: H });
        else {
          if (moving) rects.push(union(old, win));
          if (clock !== lastClock) rects.push(marks.clock);
        }
        lastClock = clock;
        if (!rects.length) {
          if (!stillSince) stillSince = t;
          if (!tilesSent && t - stillSince > 0.3) {
            tilesSent = true;
            const b = await tilesMsg(canvas, L.n - 1, [changedSinceTiles]);
            if (L.on && channel) channel.onmessage(b.buffer);
          }
          L.n--;
          return;
        }
        if (stillSince || L.n === 1) changedSinceTiles = rects[0];
        else changedSinceTiles = union(changedSinceTiles, rects[0]);
        stillSince = 0;
        tilesSent = false;
        if (enc) {
          pending.set(L.n, { n: L.n, rects });
          const vf = new VideoFrame(canvas, { timestamp: L.n });
          enc.encode(vf, { keyFrame: L.n === 1 || L.n % 300 === 0 });
          vf.close();
        } else {
          const b = await tilesMsg(canvas, L.n, rects);
          if (L.on && channel) channel.onmessage(b.buffer);
        }
      };
      L.timers.push(setInterval(tick, 33));
      const slow = !!q.get('slow');
      L.timers.push(setInterval(() => {
        const j = () => Math.random();
        send({ type: 'stats', stats: { kbps: slow ? 640 : 2500 + Math.round(j() * 400), sentKbps: slow ? 590 + Math.round(j() * 60) : 2300 + Math.round(j() * 500), rttMs: slow ? 138 + Math.round(j() * 20) : 11 + Math.round(j() * 5), baseRttMs: slow ? 121 : 9,
          queueMs: slow ? 14 : 1, loss: slow ? 3.1 : 0.1, spares: slow ? 5 : 0, fps: 30, encoder: codec ? 'stand-in H.264' : 'stand-in', group: 'X25519MLKEM768', cipher: 'AES-256-GCM', appRttMs: slow ? 140 : 12 } });
      }, 1000));
      // ?go=Drag: files over the window (?no=see|old: they can't go); ?go=Files: three dropped, one
      // too big for the room left there, a folder said back
      if (go === 'Drag') L.timers.push(setTimeout(() => send({ type: 'drag', on: true, count: 3, no: q.get('no') || '' }), 2500));
      if (go === 'Files') {
        const files = [{ n: 1, name: 'Quarterly report.pdf', size: 2_400_000 }, { n: 2, name: 'Site photos.zip', size: 48_000_000 }, { n: 3, name: 'Interview.mov', size: 9_200_000_000 }];
        L.timers.push(setTimeout(() => send({ type: 'drag', on: true, count: 4, no: '' }), 2000));
        L.timers.push(setTimeout(() => {
          send({ type: 'drag', on: false });
          send({ type: 'files', items: files, skipped: [{ name: 'Holiday', why: 'folder' }] });
          let i = 0, at = 0;
          const step = setInterval(() => {
            if (!live.on || i >= files.length) return clearInterval(step);
            const f = files[i];
            if (f.n === 3 && at > 0.3 * f.size) {
              send({ type: 'fileDone', n: 3, ok: false, why: 'room' });
              i++;
              at = 0;
              return;
            }
            at = Math.min(f.size, at + Math.max(f.size / 12, 1_500_000));
            send({ type: 'fileSent', n: f.n, sent: at });
            if (at >= f.size) {
              send({ type: 'fileDone', n: f.n, ok: true, why: '' });
              i++;
              at = 0;
            }
          }, 300);
          L.timers.push(step);
        }, 3800));
      }
      // ?go=Reconnecting: the Zirah lets its line go as its security service
      // starts again ("service-away", the words main.rs takes from
      // words::away), tries as main.rs's come_back does, and is back in 9 s
      if (go === 'Reconnecting') {
        L.timers.push(setTimeout(() => {
          const until = Date.now() + 600000;
          send({ type: 'away', why: 'service-away', seconds: 600, until, title: 'Reconnecting…',
            detail: 'The Zirah is starting its security service again, so it closed its line for a moment. Your session is kept: nothing to type, this window connects again by itself.' });
          [1, 3, 6].forEach((s, i) => L.timers.push(setTimeout(() => send({ type: 'trying', tries: i + 1, until, left: 600 - s }), s * 1000)));
          L.timers.push(setTimeout(() => send({ type: 'back', path: 'udp', relay: '' }), 9000));
        }, 2500));
      }
      // ?go=Back: the Zirah prints here (the card waits for Print… or Dismiss), then sends two
      // files, the second asked about first (&askall=1: both) and with no room here; then prints
      // again while the first pages still wait
      if (go === 'Back') {
        L.timers.push(setTimeout(() => send({ type: 'printing', n: 1, title: 'Quarterly report', ok: true, why: '' }), 2000));
        const back = [{ n: 2, name: 'Site plan.pdf', size: 6_300_000, ask: !!q.get('askall') }, { n: 3, name: 'Survey photos.zip', size: 410_000_000, ask: true }];
        L.timers.push(setTimeout(() => {
          let i = 0, at = 0;
          send({ type: 'incoming', ...back[0] });
          const step = setInterval(() => {
            if (!live.on || i >= back.length) return clearInterval(step);
            const f = back[i];
            if (f.ask && window.__mockIncomingStopped === f.n) {
              // Declined (or stopped) while it asked
              send({ type: 'incomingDone', n: f.n, ok: false, why: 'stopped' });
              i++;
              at = 0;
              if (back[i]) send({ type: 'incoming', ...back[i] });
              return;
            }
            // (an asked file comes on, but waits at a third for Accept)
            if (f.ask && window.__mockIncomingAccepted !== f.n && at >= 0.3 * f.size) return;
            if (f.n === 3 && at > 0.4 * f.size) {
              send({ type: 'incomingDone', n: 3, ok: false, why: 'room' });
              i++;
              send({ type: 'printing', n: 4, title: 'Minutes', ok: false, why: 'busy' });
              return;
            }
            at = Math.min(f.size, at + Math.max(f.size / 10, 900_000));
            send({ type: 'incomingGot', n: f.n, got: at });
            if (at >= f.size) {
              send({ type: 'incomingDone', n: f.n, ok: true, why: '' });
              i++;
              at = 0;
              if (back[i]) send({ type: 'incoming', ...back[i] });
            }
          }, 300);
          L.timers.push(step);
        }, 4200));
      }
      if (go === 'Ended') L.timers.push(setTimeout(() => send({ type: 'ended', why: 'stopped', title: 'Sharing was stopped on the Zirah', detail: 'Someone there pressed Stop, or Zirah Remote was turned off.' }), 3500));
      L.enc = enc;
    }
    function stopLive() {
      if (!live) return;
      live.on = false;
      (live.timers || []).forEach((t) => { clearInterval(t); clearTimeout(t); });
      if (live.enc) try { live.enc.close(); } catch (e) { /* closed */ }
      live.timers = [];
    }

    // -------------------------------------------------------- straight to a page
    async function demo(app) {
      const until = async (f, ms = 8000) => { for (let i = 0; i < ms / 50 && !f(); i++) await wait(50); };
      const target = { name: 'Living Room', address: '192.168.1.34:4741', look: 'frosted', id: 'ffee00112233aabb' };
      switch (go) {
        case 'Find':
          app.nav('Find');
          await wait(400);
          app.S.find.found = found();
          app.render();
          return;
        case 'Numbers':
          app.nav('Find');
          app.pickTarget(target);
          app.S.find.digits = '4829';
          app.render();
          return;
        case 'Checking':
        case 'Words':
        case 'Paired':
          app.nav('Find');
          app.pickTarget(target);
          app.S.find.digits = '482913';
          app.pairGo();
          return;
        case 'Reaching':
        case 'SignIn':
        case 'KeyChanged':
        case 'NoAnswer':
          app.connect(zirahs[0] ? zirahs[0].id : '');
          return;
        case 'Wrong':
        case 'Waiting':
        case 'Live':
        case 'Panel':
        case 'Drag':
        case 'Files':
        case 'Back':
        case 'Ended':
        case 'Reconnecting':
        case 'NoCodec': {
          const z = (q.get('see') ? zirahs[2] : zirahs[0]) || zirahs[0];
          app.connect(z.id);
          await until(() => app.S.conn && app.S.conn.stage === 'password');
          const pw = document.getElementById('password');
          if (pw) pw.value = go === 'Wrong' ? 'wrong' : 'right';
          app.ACT.signIn();
          if (go === 'Panel') {
            await until(() => app.S.page === 'Live');
            await wait(2300);
            app.ACT.panel();
          }
          return;
        }
      }
    }

    return {
      mock: true,
      invoke: async (cmd, args) => {
        const h = handlers[cmd];
        if (!h) throw { code: 'mock', message: 'The stand-in has no ' + cmd };
        return h(args || {});
      },
      Channel: class {
        constructor() { this.onmessage = null; }
      },
      win: {
        close: () => {}, minimize: () => {}, toggleMaximize: () => {},
        setFullscreen: async (on) => {
          try { if (on) await document.documentElement.requestFullscreen(); else if (document.fullscreenElement) await document.exitFullscreen(); } catch (e) { /* fine */ }
        }
      },
      demo
    };
  }
  return { api };
})();
