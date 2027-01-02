// The Zirah's screen in the window, and this computer's keys and pointer back
// to it (src/remote/CONTRACT.md, "The picture").
//
// Two layers the size of the Zirah's screen, one over the other:
//   the picture  H.264 frames, decoded with WebCodecs (VideoDecoder, the
//                system's own decoder), each drawn whole, scaled to the
//                Zirah's screen size whatever size the decoder gives
//   the tiles    exact rectangles as PNG, sent once the screen stands still,
//                drawn on a see-through layer of their own above the picture
// Every frame carries the rectangles that changed. Drawing a frame clears
// the tile layer only inside them, so sharp text stays sharp where nothing
// moved; and a tile is skipped if a frame after the one it follows changed
// its spot already. A gap in the frame numbers, or a decoder error, stops the
// deltas until the next key frame (the line asks the Zirah for one after a
// gap; after a decoder error the page asks, by REFRESH).
//
// One pointer (CONTRACT.md "One pointer"): in "see and use" a Zirah that can
// leaves its pointer out of the pictures and says its shape; this computer's
// own pointer takes that shape over the picture (moving at once, as the
// person's hand does), is hidden where the Zirah has none, and where the
// pictures have it drawn in (a screen whose pointer can't be left out). When
// someone at the Zirah (or an app there) moves it away from where this
// computer put it, it is drawn here at its place until this pointer moves.
'use strict';
const ZirahLive = (function () {
  const supported = () => typeof window.VideoDecoder === 'function' && typeof window.EncodedVideoChunk === 'function';
  const BUTTONS = { 0: 1, 1: 2, 2: 3, 3: 8, 4: 9 };   // DOM's buttons → left, middle, right, back, forward
  const overlap = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
  const inside = (a, b) => a.x >= b.x && a.y >= b.y && a.x + a.w <= b.x + b.w && a.y + a.h <= b.y + b.h;

  function create(opts) {
    // opts: { stage: element, send(events) → Promise, mac: bool, onInfo(info), onProblem(text|null),
    //         power() (Ctrl+Alt+Del), letGo() (⌃⌥⇧L), pressed() (the picture was clicked),
    //         feed: the window (0 the main one; 1…3 the others in full screen: CONTRACT.md "Several screens") }
    const stage = opts.stage;
    const feed = opts.feed || 0;
    // (the pointer, the size and a lost picture are this window's: the Zirah's screen it shows)
    const own = (events) => (feed ? events.map((e) => (e.t === 'pointer' || e.t === 'view' || e.t === 'refresh' ? { ...e, feed } : e)) : events);
    const sendOut = (events) => opts.send(own(events));
    const screen = document.createElement('div');
    screen.className = 'screen';
    screen.tabIndex = 0;
    screen.setAttribute('role', 'img');
    screen.setAttribute('aria-label', 'The Zirah’s screen');
    const pic = document.createElement('canvas');
    const sharp = document.createElement('canvas');
    const ring = document.createElement('div');
    ring.className = 'ring';
    // For work (the Zirah takes text): where this computer's input method
    // types (Chinese, Japanese, Korean, emoji), unseen; what it composes goes
    // to the Zirah as text. Keys that aren't an input method's go as keys.
    const ime = document.createElement('textarea');
    ime.className = 'ime';
    ime.setAttribute('aria-hidden', 'true');
    ime.setAttribute('autocomplete', 'off');
    ime.setAttribute('autocorrect', 'off');
    ime.setAttribute('autocapitalize', 'off');
    ime.spellcheck = false;
    ime.tabIndex = -1;
    Object.assign(ime.style, { position: 'absolute', left: '0px', top: '0px', width: '2px', height: '20px', opacity: '0', border: '0', padding: '0',
                               resize: 'none', overflow: 'hidden', outline: 'none', background: 'transparent', color: 'transparent', caretColor: 'transparent', zIndex: '0',
                               pointerEvents: 'none' });   // (clicks and the wheel are the picture's)
    // (the Zirah's pointer where it is, while that isn't under this computer's)
    const mark = document.createElement('img');
    mark.className = 'mark';
    mark.alt = '';
    mark.draggable = false;
    mark.hidden = true;
    screen.append(pic, sharp, mark);
    stage.append(screen, ring, ime);
    const pctx = pic.getContext('2d', { alpha: false, desynchronized: true });
    const tctx = sharp.getContext('2d');

    const L = {
      W: 0, H: 0, codec: 'avc1.640033', can: 'see',
      dec: null, needKey: true, lastIn: null, rects: new Map(),
      early: [],          // frames that came while the decoder was being set up
      tiles: [],          // {after, x, y, w, h, bmp}: what the tile layer holds
      drawn: [],          // {n, rects}: frames drawn lately, for skipping old tiles
      frames: 0, shown: 0, dropped: 0, keyWaits: 0, tileCount: 0, tileSkipped: 0, errors: 0,
      decodeMs: 0, size: '', hardware: '', stopped: false,
      text: false, power: false,  // for work: the Zirah takes text, and the power menu (its HELLO)
      view: false         // the Zirah draws at this window's size (go's view; CONTRACT.md "The app's window")
    };
    const target = () => (L.text && L.can === 'use' ? ime : screen);
    const focusTarget = () => target().focus({ preventScroll: true });

    // ---------------------------------------------------------- fitting
    function fit() {
      if (!L.W || !L.H) return;
      const sw = stage.clientWidth, sh = stage.clientHeight;
      const dpr = window.devicePixelRatio || 1;
      if (L.view && Math.abs(L.W - sw * dpr) <= 2 && Math.abs(L.H - sh * dpr) <= 2) {
        // Drawn at this window's size: each of its pixels on one of this
        // screen's, not scaled by a hair (and on whole pixels of it)
        const w = L.W / dpr, h = L.H / dpr;
        const left = Math.round((sw - w) / 2 * dpr) / dpr, top = Math.round((sh - h) / 2 * dpr) / dpr;
        Object.assign(screen.style, { width: w + 'px', height: h + 'px', left: left + 'px', top: top + 'px' });
        pointerFit();
        return;
      }
      const s = Math.min(sw / L.W, sh / L.H);
      const w = Math.round(L.W * s), h = Math.round(L.H * s);
      Object.assign(screen.style, { width: w + 'px', height: h + 'px', left: Math.round((sw - w) / 2) + 'px', top: Math.round((sh - h) / 2) + 'px' });
      pointerFit();
    }

    // ---------------------------------------------------------- one pointer
    // P.what: null (the Zirah says nothing: this computer's own arrow), 'none',
    // 'shape', 'drawn'; P.at: where the Zirah's is, while it isn't under this one
    const P = { what: null, png: null, url: '', w: 0, h: 0, hx: 0, hy: 0, sc: 1, img: null, at: null, made: '', n: 0 };
    // WebKit takes a cursor of at most 128 of its points (a bigger one isn't shown)
    const MOST_CURSOR = 128;
    const cursorSet = (() => {
      const t = 'url("data:,x") 1x';
      if (window.CSS && CSS.supports) {
        if (CSS.supports('cursor', 'image-set(' + t + ') 1 1, default')) return 'image-set';
        if (CSS.supports('cursor', '-webkit-image-set(' + t + ') 1 1, default')) return '-webkit-image-set';
      }
      return '';
    })();
    // The picture's points to the Zirah's pixels
    const scaleNow = () => {
      const w = parseFloat(screen.style.width);
      return L.W && w > 0 ? w / L.W : 0;
    };
    // The pointer's points to its pixels there: as the picture, but never
    // smaller than on the Zirah's own screen (a 1920-wide screen in a window
    // 1040 wide would have a 13-point arrow)
    const pointerScale = (s) => Math.max(s, 1 / (P.sc || 1));
    // (and at most a cursor's: the cursor and the mark alike)
    const pointerSize = (s) => {
      const ps = pointerScale(s);
      return ps * Math.min(1, MOST_CURSOR / Math.max(P.w * ps, P.h * ps, 1));
    };
    function pointerFit() {
      if (P.what !== 'shape' || !P.img) return;
      const s = scaleNow();
      const dpr = window.devicePixelRatio || 1;
      const key = s.toFixed(4) + '@' + dpr + '#' + P.n;
      if (!s || key === P.made) return placeMark();
      P.made = key;
      // Its size here: as big as on the Zirah's screen in the picture (no
      // smaller than there), at most a cursor's
      const ps = pointerSize(s);
      const cw = P.w * ps, ch = P.h * ps;
      const c = document.createElement('canvas');
      c.width = Math.max(1, Math.round(cw * (cursorSet ? dpr : 1)));
      c.height = Math.max(1, Math.round(ch * (cursorSet ? dpr : 1)));
      const g = c.getContext('2d');
      g.imageSmoothingEnabled = true;
      g.imageSmoothingQuality = 'high';
      g.drawImage(P.img, 0, 0, c.width, c.height);
      const hx = Math.min(Math.max(Math.round(P.hx * ps), 0), Math.max(0, Math.round(cw) - 1));
      const hy = Math.min(Math.max(Math.round(P.hy * ps), 0), Math.max(0, Math.round(ch) - 1));
      const url = c.toDataURL('image/png');
      const image = cursorSet ? cursorSet + '(url("' + url + '") ' + (c.width / cw) + 'x)' : 'url("' + url + '")';
      screen.style.cursor = image + ' ' + hx + ' ' + hy + ', default';
      placeMark();
    }
    // The Zirah's pointer drawn where it is, while that isn't under this one
    function placeMark() {
      const s = scaleNow();
      if (!P.at || P.what !== 'shape' || !P.url || !s) {
        mark.hidden = true;
        return;
      }
      // (its hot spot where the Zirah's is in the picture, at the size the cursor has)
      const ps = pointerSize(s);
      Object.assign(mark.style, { left: P.at.x * s - P.hx * ps + 'px', top: P.at.y * s - P.hy * ps + 'px', width: P.w * ps + 'px', height: P.h * ps + 'px' });
      mark.hidden = false;
    }
    function pointerAs(what) {
      P.what = what;
      P.at = null;
      if (what !== 'shape') {
        P.made = '';
        // (none over the picture: the Zirah hid it, or draws it in the picture)
        screen.style.cursor = what === 'none' || what === 'drawn' ? 'none' : '';
      }
      placeMark();
    }
    // [4, what, …] (main.rs to_page POINTER, the line's media::pointer_look)
    function pointer(b) {
      if (L.stopped || L.can !== 'use' || b.length < 2) return;
      const u16 = (i) => (b[i] << 8) | b[i + 1];
      switch (b[1]) {
        case 0: return pointerAs('none');
        case 2: return pointerAs('drawn');
        case 3:
          if (b.length >= 6 && P.what === 'shape') {
            P.at = { x: u16(2), y: u16(4) };
            placeMark();
          }
          return;
        case 4:
          P.at = null;
          placeMark();
          return;
        case 1: {
          if (b.length < 12) return;
          const n = ++P.n;
          const png = b.subarray(12);
          P.w = u16(2); P.h = u16(4); P.hx = u16(6); P.hy = u16(8);
          P.sc = Math.min(Math.max(u16(10) / 120, 0.5), 8);
          P.what = 'shape';
          P.at = null;
          if (P.url) URL.revokeObjectURL(P.url);
          P.url = '';
          P.img = null;
          placeMark();
          if (!png.length) {
            // (too big to send, or the Zirah couldn't read it: this computer's own arrow)
            P.made = '';
            screen.style.cursor = '';
            return;
          }
          P.url = URL.createObjectURL(new Blob([png], { type: 'image/png' }));
          mark.src = P.url;
          const img = new Image();
          img.onload = () => {
            if (n !== P.n) return;
            P.img = img;
            P.made = '';
            pointerFit();
          };
          img.onerror = () => { if (n === P.n) screen.style.cursor = ''; };
          img.src = P.url;
          return;
        }
        default: return;
      }
    }

    // The window's size, for a Zirah that draws at it (go's view): its size
    // in this screen's own pixels and the screen's scale, at the start and
    // 150 ms after it stops changing (or the window goes to another screen)
    let viewTimer = 0, lastView = '';
    function viewNow() {
      viewTimer = 0;
      if (!L.view || L.stopped) return;
      const dpr = window.devicePixelRatio || 1;
      const w = Math.round(stage.clientWidth * dpr), h = Math.round(stage.clientHeight * dpr);
      if (w < 1 || h < 1) return;
      const key = w + 'x' + h + '@' + dpr;
      if (key === lastView) return;
      lastView = key;
      Promise.resolve(sendOut([{ t: 'view', width: w, height: h, scale: dpr }])).catch(() => {});
    }
    function viewSoon() {
      if (!L.view || L.stopped) return;
      clearTimeout(viewTimer);
      viewTimer = setTimeout(viewNow, 150);
    }
    let dprQuery = null;
    function watchScale() {
      if (dprQuery) dprQuery.removeEventListener('change', scaleChanged);
      dprQuery = window.matchMedia('(resolution: ' + (window.devicePixelRatio || 1) + 'dppx)');
      dprQuery.addEventListener('change', scaleChanged);
    }
    function scaleChanged() {
      watchScale();
      fit();
      viewSoon();
    }
    watchScale();
    const ro = new ResizeObserver(() => { fit(); viewSoon(); });
    ro.observe(stage);

    function size(w, h) {
      if (w === L.W && h === L.H) return;
      // (the picture it had, scaled, until the new one comes: the new size's
      // first picture may have come before the word of it)
      let had = null;
      if (L.W && L.H) {
        had = document.createElement('canvas');
        had.width = L.W;
        had.height = L.H;
        had.getContext('2d').drawImage(pic, 0, 0);
      }
      L.W = w; L.H = h;
      pic.width = w; pic.height = h;
      sharp.width = w; sharp.height = h;
      pctx.fillStyle = '#05070B';
      pctx.fillRect(0, 0, w, h);
      if (had) pctx.drawImage(had, 0, 0, w, h);
      for (const t of L.tiles) t.bmp.close && t.bmp.close();
      L.tiles = [];
      L.drawn = [];
      fit();
    }

    // ---------------------------------------------------------- the decoder
    function problem(text) {
      if (opts.onProblem) opts.onProblem(text);
    }

    async function configure(codec) {
      L.codec = codec || 'avc1.640033';
      if (!supported()) {
        problem('nocodec');
        return false;
      }
      const cfg = { codec: L.codec, optimizeForLatency: true };
      try {
        const ok = await VideoDecoder.isConfigSupported(cfg);
        if (!ok.supported) {
          problem('nocodec:' + L.codec);
          return false;
        }
      } catch (e) {
        problem('nocodec:' + L.codec);
        return false;
      }
      // A bigger picture later (the window's size on a covered Zirah, or its
      // own screen made bigger) may need a higher H.264 level than GO named:
      // one with room for 4096 × 2304 (level 5.1), if this computer has it
      L.goCodec = L.codec;
      L.bigCodec = null;
      if (/^avc1\.[0-9a-f]{4}[0-9a-f]{2}$/i.test(L.codec) && parseInt(L.codec.slice(-2), 16) < 0x33) {
        const big = L.codec.slice(0, -2) + '33';
        try {
          if ((await VideoDecoder.isConfigSupported({ codec: big, optimizeForLatency: true })).supported) L.bigCodec = big;
        } catch (e) { /* not this one: GO's stays */ }
      }
      newDecoder();
      // The first key frame may have come with GO, before the decoder was ready
      const early = L.early.splice(0);
      for (const b of early) frame(b);
      return true;
    }

    function newDecoder() {
      if (L.dec) try { L.dec.close(); } catch (e) { /* closed already */ }
      L.dec = new VideoDecoder({ output: shown, error: failed });
      L.dec.configure({ codec: L.codec, optimizeForLatency: true });
      L.needKey = true;
    }

    function failed(e) {
      L.errors++;
      L.needKey = true;
      L.keyWaits++;
      L.rects.clear();
      console.warn('decoder:', e && e.message);
      // A new decoder, fed again from the next key frame, which is asked for
      // now (also when it may only see: it moves nothing there)
      try { newDecoder(); } catch (x) { problem('decoder'); }
      if (!L.stopped) Promise.resolve(sendOut([{ t: 'refresh' }])).catch(() => {});
    }

    // A frame from the channel: [1] u32 number, u8 key, u16 count, rects, H.264
    function frame(b) {
      if (L.stopped) return;
      if (!L.dec) {
        if (L.early.length < 240) L.early.push(b);
        return;
      }
      const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
      const n = dv.getUint32(1), key = b[5] === 1;
      const count = dv.getUint16(6);
      const rects = [];
      for (let i = 0; i < count; i++) {
        const o = 8 + i * 8;
        rects.push({ x: dv.getUint16(o), y: dv.getUint16(o + 2), w: dv.getUint16(o + 4), h: dv.getUint16(o + 6) });
      }
      const h264 = b.subarray(8 + count * 8);
      L.frames++;
      if (L.lastIn !== null && n !== L.lastIn + 1 && !key) {
        // A frame was given up on the way: deltas from here would draw on a
        // picture this side never had
        if (!L.needKey) L.keyWaits++;
        L.needKey = true;
      }
      L.lastIn = n;
      if (L.needKey && !key) {
        L.dropped++;
        return;
      }
      if (L.dec.state !== 'configured') {
        try { newDecoder(); } catch (e) { problem('decoder'); return; }
        if (!key) { L.dropped++; return; }
      }
      L.needKey = false;
      L.rects.set(n, { rects, at: performance.now() });
      try {
        L.dec.decode(new EncodedVideoChunk({ type: key ? 'key' : 'delta', timestamp: n, data: h264 }));
      } catch (e) {
        failed(e);
      }
    }

    function shown(vf) {
      const n = vf.timestamp;
      const r = L.rects.get(n);
      // (no B-frames: frames come out in the order they went in)
      for (const k of L.rects.keys()) {
        if (k <= n) L.rects.delete(k);
        else break;
      }
      if (!L.W) size(vf.displayWidth, vf.displayHeight);
      // A Zirah before 0.9.14 sends its screen rounded up to whole 16-pixel
      // blocks with nothing to say the rows past it are padding (1080 as
      // 1088): only the screen's part, at its own pixels, not all of it
      // squeezed in (the video sat up to 8 rows above the exact tiles: a
      // blinking caret half a line off). A picture of another size (the screen
      // just changed) is fitted, as before
      const dw = vf.displayWidth, dh = vf.displayHeight;
      if (Math.abs(dw - L.W) < 16 && Math.abs(dh - L.H) < 16) {
        const w = Math.min(dw, L.W), h = Math.min(dh, L.H);
        pctx.drawImage(vf, 0, 0, w, h, 0, 0, w, h);
      } else {
        pctx.drawImage(vf, 0, 0, L.W, L.H);
      }
      L.size = vf.displayWidth + '×' + vf.displayHeight;
      vf.close();
      L.shown++;
      if (r) {
        L.decodeMs = L.decodeMs * 0.9 + (performance.now() - r.at) * 0.1;
        unsharpen(n, r.rects);
      }
    }

    // ---------------------------------------------------------- the tile layer
    // Frame n changed these rectangles: tiles older than n are no longer what
    // the screen shows there; tiles newer than n (a frame still in the
    // decoder) are, and stay.
    function unsharpen(n, rects) {
      if (!rects.length) return;
      L.drawn.push({ n, rects });
      if (L.drawn.length > 240) L.drawn.splice(0, L.drawn.length - 240);
      if (!L.tiles.length) return;
      for (const r of rects) {
        if (!L.tiles.some((t) => overlap(t, r))) continue;
        tctx.clearRect(r.x, r.y, r.w, r.h);
        for (const t of L.tiles) {
          if (t.after >= n && overlap(t, r)) {
            tctx.save();
            tctx.beginPath();
            tctx.rect(r.x, r.y, r.w, r.h);
            tctx.clip();
            tctx.drawImage(t.bmp, t.x, t.y, t.w, t.h);
            tctx.restore();
          }
        }
      }
      L.tiles = L.tiles.filter((t) => {
        const gone = t.after < n && rects.some((r) => inside(t, r));
        if (gone && t.bmp.close) t.bmp.close();
        return !gone;
      });
    }

    const changedSince = (after, t) => L.drawn.some((f) => f.n > after && f.rects.some((r) => overlap(r, t)));

    // Tiles from the channel: [2] u32 after, u16 count, each u16 x, y, w, h, u32 length, PNG
    async function tiles(b) {
      if (L.stopped || !L.W) return;
      const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
      const after = dv.getUint32(1);
      const count = dv.getUint16(5);
      const list = [];
      let o = 7;
      for (let i = 0; i < count && o + 12 <= b.length; i++) {
        const t = { after, x: dv.getUint16(o), y: dv.getUint16(o + 2), w: dv.getUint16(o + 4), h: dv.getUint16(o + 6) };
        const len = dv.getUint32(o + 8);
        o += 12;
        if (o + len > b.length) break;
        t.png = b.slice(o, o + len);
        o += len;
        list.push(t);
      }
      const wanted = list.filter((t) => {
        const skip = changedSince(after, t);
        if (skip) L.tileSkipped++;
        return !skip;
      });
      const bitmaps = await Promise.all(wanted.map((t) => createImageBitmap(new Blob([t.png], { type: 'image/png' })).catch(() => null)));
      wanted.forEach((t, i) => {
        const bmp = bitmaps[i];
        if (!bmp) return;
        // (a frame may have changed the spot while the PNG was read)
        if (L.stopped || changedSince(after, t)) {
          L.tileSkipped++;
          bmp.close();
          return;
        }
        tctx.clearRect(t.x, t.y, t.w, t.h);
        tctx.drawImage(bmp, t.x, t.y, t.w, t.h);
        delete t.png;
        t.bmp = bmp;
        L.tiles = L.tiles.filter((old) => {
          const gone = inside(old, t);
          if (gone && old.bmp.close) old.bmp.close();
          return !gone;
        });
        L.tiles.push(t);
        L.tileCount++;
      });
    }

    // ---------------------------------------------------------- input
    const Q = [];
    let flying = false;
    let hold = null;    // ⌘V/Ctrl+V: this computer's clipboard goes over first
    function send(ev) {
      if (L.can !== 'use' || L.stopped) return;
      const last = Q.length ? Q[Q.length - 1] : null;
      if (ev.t === 'pointer' && last && last.t === 'pointer') Q[Q.length - 1] = ev;
      // (text typed a character at a time goes as one, up to 4 KB: the Zirah
      // types each piece before what comes after it)
      else if (ev.t === 'text' && last && last.t === 'text' && last.text.length + ev.text.length <= 4096) Q[Q.length - 1] = { t: 'text', text: last.text + ev.text };
      else Q.push(ev);
      flush();
    }
    function flush() {
      if (flying || !Q.length) return;
      if (hold) {
        hold.finally(() => { hold = null; flush(); });
        return;
      }
      const batch = Q.splice(0);
      flying = true;
      Promise.resolve(sendOut(batch)).catch(() => {}).finally(() => {
        flying = false;
        flush();
      });
    }

    function place(e) {
      const r = screen.getBoundingClientRect();
      if (!r.width || !r.height) return null;
      const x = Math.max(0, Math.min(L.W - 1, Math.floor((e.clientX - r.left) * L.W / r.width)));
      const y = Math.max(0, Math.min(L.H - 1, Math.floor((e.clientY - r.top) * L.H / r.height)));
      return { x, y };
    }
    let slow = false;
    function moved(e) {
      const sr = stage.getBoundingClientRect();
      ring.style.left = (e.clientX - sr.left) + 'px';
      ring.style.top = (e.clientY - sr.top) + 'px';
      // (an input method's candidates show by the pointer)
      ime.style.left = Math.max(0, e.clientX - sr.left) + 'px';
      ime.style.top = Math.max(0, e.clientY - sr.top) + 'px';
      ring.classList.toggle('on', slow && L.can === 'use');
      const p = place(e);
      if (p) send({ t: 'pointer', x: p.x, y: p.y });
    }
    screen.addEventListener('pointermove', moved);
    screen.addEventListener('pointerdown', (e) => {
      focusTarget();
      if (opts.pressed) opts.pressed();
      const b = BUTTONS[e.button];
      if (!b) return;
      e.preventDefault();
      try { screen.setPointerCapture(e.pointerId); } catch (x) { /* fine */ }
      const p = place(e);
      if (p) send({ t: 'pointer', x: p.x, y: p.y });
      send({ t: 'button', button: b, down: true });
    });
    screen.addEventListener('pointerup', (e) => {
      const b = BUTTONS[e.button];
      if (!b) return;
      e.preventDefault();
      send({ t: 'button', button: b, down: false });
    });
    screen.addEventListener('pointerleave', () => ring.classList.remove('on'));
    screen.addEventListener('contextmenu', (e) => e.preventDefault());
    // (back and forward buttons would go back in the page's history otherwise)
    screen.addEventListener('auxclick', (e) => e.preventDefault());

    // The wheel in 120ths of a notch (+ is down and right): a notch is 100
    // pixels or 3 lines here; gathered and sent every 16 ms
    let wx = 0, wy = 0, wheelTimer = 0;
    screen.addEventListener('wheel', (e) => {
      e.preventDefault();
      const k = e.deltaMode === 1 ? 40 : e.deltaMode === 2 ? 360 : 1.2;
      wx += e.deltaX * k;
      wy += e.deltaY * k;
      if (!wheelTimer) wheelTimer = setTimeout(() => {
        wheelTimer = 0;
        const dx = Math.trunc(wx), dy = Math.trunc(wy);
        wx -= dx;
        wy -= dy;
        if (dx || dy) send({ t: 'wheel', dx: Math.max(-32768, Math.min(32767, dx)), dy: Math.max(-32768, Math.min(32767, dy)) });
      }, 16);
    }, { passive: false });

    // Keys, by their place on the keyboard (keys.js)
    const held = new Map();
    // Modifiers down at the Zirah only because a key's own event said so (their
    // own key's event came first, or never): let go once no other key is down
    const added = new Set();
    const tap = (code) => { send({ t: 'key', code, down: true }); send({ t: 'key', code, down: false }); };
    const press = (place, code) => { held.set(place, code); send({ t: 'key', code, down: true }); };
    const lift = (place) => {
      const code = held.get(place);
      held.delete(place);
      added.delete(place);
      if (code) send({ t: 'key', code, down: false });
    };
    function releaseAll() {
      for (const code of held.values()) send({ t: 'key', code, down: false });
      held.clear();
      added.clear();
    }
    // The Zirah's modifiers as this key's event has them (keys.js modsFor)
    function modsAs(e) {
      const m = ZirahKeys.modsFor(e, (p) => held.has(p));
      for (const p of m.lift) lift(p);
      for (const p of m.press) {
        press(p, ZirahKeys.evdev(p));
        added.add(p);
      }
    }
    const othersDown = () => [...held.keys()].some((p) => !ZirahKeys.MODIFIERS.has(p));
    function liftAdded() {
      if (!othersDown()) for (const p of [...added]) lift(p);
    }
    // What each key types on this computer's layout (the app's key_table: a
    // Mac's), asked for at the start, when the window comes to the front and
    // when the Zirah takes a new layout from here; null where it isn't known
    let typed = null;
    // When a program last typed here (a key event taken for its characters):
    // for a second after, a key goes down and up at once, as such a program
    // may never say it went up (the Zirah would repeat it)
    let typingAt = -1e9;
    function learnKeys() {
      if (!opts.keyTable || L.stopped) return;
      Promise.resolve(opts.keyTable()).then((t) => { typed = t && typeof t === 'object' ? t : null; }).catch(() => {});
    }
    // An input method at work (composing, or a key it took): its text comes at compositionend
    const imeKey = (e) => L.text && L.can === 'use' && (e.isComposing || e.keyCode === 229);
    function keydown(e) {
      if (L.stopped) return;
      // ⌘Q quits Zirah Remote, as on any Mac (its own menu has it)
      if (opts.mac && e.metaKey && e.code === 'KeyQ') {
        releaseAll();
        return;
      }
      if (imeKey(e)) return;
      e.preventDefault();
      e.stopPropagation();
      // ⌃⌥⇧L: this computer's own shortcuts are its own again
      if (e.code === 'KeyL' && e.ctrlKey && e.altKey && e.shiftKey && !e.metaKey) {
        if (!e.repeat && opts.letGo) opts.letGo();
        return;
      }
      // Ctrl+Alt+Del (this computer keeps those three for itself), ⌃⌥⌫ on a
      // Mac, Ctrl+Alt+End as remote desktops have it: the Zirah's lock and power menu
      if (L.power && e.ctrlKey && e.altKey && !e.shiftKey && (e.code === 'Delete' || e.code === 'Backspace' || e.code === 'End')) {
        if (!e.repeat && opts.power) opts.power();
        return;
      }
      // A program typing (key code 0 with the character it means): the
      // characters, as text, or the key it names; never its key's own letter.
      // (Text only to a Zirah that takes it: to one that doesn't, the key, as ever.)
      const other = ZirahKeys.stands(e, typed);
      if (other && (other.key || (L.text && L.can === 'use'))) {
        // (the same key, still down from a press whose way up never came: up first)
        if (held.has(e.code) && !e.repeat) lift(e.code);
        typingAt = performance.now();
        if (other.key) tap(other.key);
        else sendText(other.text);
        return;
      }
      const code = ZirahKeys.evdev(e.code);
      if (!code) return;
      // macOS says Caps Lock went down when it turns on, up when it turns off
      if (opts.mac && e.code === 'CapsLock') return tap(code);
      // The Zirah repeats a held key by itself
      if (e.repeat) return;
      const modifier = ZirahKeys.MODIFIERS.has(e.code);
      if (!modifier) modsAs(e);
      // Down here already, with no repeat: its way up never came (a program
      // that sends only presses). Up first, or the Zirah takes this press for
      // the same one and it's lost (one letter short)
      if (held.has(e.code)) lift(e.code);
      if (e.code === 'KeyV' && (e.metaKey || e.ctrlKey) && opts.beforePaste && !hold) hold = Promise.resolve(opts.beforePaste()).catch(() => {});
      // macOS never says a key went up while ⌘ is held: press and let go at once
      if (opts.mac && e.metaKey && !modifier) return tap(code);
      press(e.code, code);
      if (!modifier && performance.now() - typingAt < 1000) {
        lift(e.code);
        liftAdded();
      }
    }
    function keyup(e) {
      if (L.stopped) return;
      if (opts.mac && e.metaKey && e.code === 'KeyQ') return;
      if (imeKey(e) && !held.has(e.code)) return;
      e.preventDefault();
      e.stopPropagation();
      const code = ZirahKeys.evdev(e.code);
      if (!code) return;
      if (opts.mac && e.code === 'CapsLock') return tap(code);
      if (held.has(e.code)) lift(e.code);
      if (opts.mac && (e.code === 'MetaLeft' || e.code === 'MetaRight')) {
        for (const p of [...held.keys()]) {
          if (!ZirahKeys.MODIFIERS.has(p)) lift(p);
        }
      }
      liftAdded();
    }
    // What an input method composed, and what a picker typed (the Mac's
    // emoji and symbols, an accent held down): to the Zirah as text
    let composed = null;
    function sendText(text) {
      if (!text || !L.text || L.can !== 'use') return;
      send({ t: 'text', text });
    }
    ime.addEventListener('compositionend', (e) => {
      composed = { text: e.data, at: performance.now() };
      sendText(e.data);
      ime.value = '';
    });
    ime.addEventListener('input', (e) => {
      if (e.isComposing || String(e.inputType || '').includes('Composition')) return;
      // (some web views also say "input" with the text just composed)
      const again = composed && composed.text === e.data && performance.now() - composed.at < 80;
      if (!again && e.data && (e.inputType === 'insertText' || e.inputType === 'insertReplacementText')) sendText(e.data);
      ime.value = '';
    });
    const away = () => releaseAll();
    const hidden = () => { if (document.hidden) releaseAll(); };
    window.addEventListener('keydown', keydown, true);
    window.addEventListener('keyup', keyup, true);
    window.addEventListener('blur', away);
    window.addEventListener('focus', learnKeys);
    document.addEventListener('visibilitychange', hidden);

    return {
      async go(g) {
        L.can = g.can === 'use' ? 'use' : 'see';
        L.text = Array.isArray(g.desk) && g.desk.includes('text');
        L.power = Array.isArray(g.desk) && g.desk.includes('power');
        L.view = g.view === true;
        screen.classList.toggle('see', L.can !== 'use');
        if (g.width && g.height) size(g.width, g.height);
        viewNow();
        if (L.can === 'use') learnKeys();
        const ok = await configure(g.codec);
        focusTarget();
        return ok;
      },
      screen(s) {
        // A new size (or another of the Zirah's screens): its first picture is a
        // whole one, which may have come before this word of it (the word comes
        // on the line's stream, the pictures as datagrams); the pictures after it
        // are right, so none is dropped here (a lost one is found by its number)
        if (s.width && s.height) size(s.width, s.height);
        // (more 16 × 16 blocks than level 4.2's 8704: a decoder told level 5.1;
        // back to GO's when it's smaller again. A new decoder starts at a whole
        // picture, so one is asked for: the one that came may have gone to the old)
        if (L.dec && L.goCodec && s.width && s.height) {
          const blocks = Math.ceil(s.width / 16) * Math.ceil(s.height / 16);
          const want = blocks > 8704 && L.bigCodec ? L.bigCodec : L.goCodec;
          if (want !== L.codec) {
            L.codec = want;
            try { newDecoder(); } catch (e) { problem('decoder'); }
            if (!L.stopped) Promise.resolve(sendOut([{ t: 'refresh' }])).catch(() => {});
          }
        }
      },
      frame,
      tiles,
      pointer,
      /** The line's round trip, for the ring round the pointer past 80 ms */
      roundTrip(ms) {
        slow = ms > 80;
        if (!slow) ring.classList.remove('on');
      },
      info: () => ({ width: L.W, height: L.H, codec: L.codec, decoded: L.size, frames: L.frames, shown: L.shown, dropped: L.dropped,
                     keyWaits: L.keyWaits, errors: L.errors, tiles: L.tiles.length, tilesDrawn: L.tileCount, tilesSkipped: L.tileSkipped,
                     decodeMs: Math.round(L.decodeMs * 10) / 10, waitingForKey: L.needKey, view: L.view }),
      releaseAll,
      /** The Zirah took a new layout from here: what each key types, again */
      keysChanged: learnKeys,
      /** The connection ended: the last picture stays, keys and the pointer stay here */
      end() {
        releaseAll();
        flush();
        L.stopped = true;
        L.can = 'see';
        ring.classList.remove('on');
        pointerAs(null);
        screen.classList.add('see');
      },
      focus: focusTarget,
      stop() {
        if (!L.stopped) {
          releaseAll();
          flush();
        }
        L.stopped = true;
        window.removeEventListener('keydown', keydown, true);
        window.removeEventListener('keyup', keyup, true);
        window.removeEventListener('blur', away);
        window.removeEventListener('focus', learnKeys);
        document.removeEventListener('visibilitychange', hidden);
        ro.disconnect();
        clearTimeout(viewTimer);
        if (dprQuery) dprQuery.removeEventListener('change', scaleChanged);
        if (L.dec) try { L.dec.close(); } catch (e) { /* closed */ }
        for (const t of L.tiles) t.bmp.close && t.bmp.close();
        L.tiles = [];
        if (P.url) URL.revokeObjectURL(P.url);
        screen.remove();
        ring.remove();
        ime.remove();
      }
    };
  }

  return { create, supported };
})();
