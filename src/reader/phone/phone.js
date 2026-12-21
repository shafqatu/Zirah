// Zirah Reader on the phone: photos of pages go to this computer, each locked
// before it leaves with the key from the code Zirah Reader shows. The key is in
// this page's address after the #, which browsers never send anywhere, so the
// computer's helper (zirah-reader-scanhelper) only ever holds locked pages, and
// Zirah Reader opens them (libsodium's crypto_secretbox_open_easy: the same
// XSalsa20-Poly1305 box as nacl.secretbox here).
//
// What goes to the computer, each page: POST <base>/page with nonce (24
// bytes) followed by nacl.secretbox(photo, nonce, key). The photo is made at
// most 3000 pixels on its longest side and saved again as a JPEG, which keeps
// uploads quick and leaves out what the camera wrote into the file (such as
// where the photo was taken).
'use strict';

(function () {
  const MAX_SIDE = 3000;
  const QUALITY = 0.9;
  const base = document.body.dataset.base;
  const $ = (id) => document.getElementById(id);
  const els = {
    take: $('take'), choose: $('choose'), again: $('again'),
    takeBtn: $('take-btn'), chooseBtn: $('choose-btn'), againBtn: $('again-btn'),
    problem: $('problem'), problemTitle: $('problem-title'), problemText: $('problem-text'),
    note: $('note'), noteTitle: $('note-title'), noteClose: $('note-close'),
    sentLabel: $('sent-label'), sent: $('sent'),
  };

  let key = null;
  let ended = false;
  let lastN = 0;        // the highest page number the computer has given
  let guessN = 0;       // for naming pages not sent yet
  let noteAfter = 0;    // notes from the computer already seen
  let againFor = 0;     // the page a "Take it again" photo is for
  let unreachable = false;
  const queue = [];
  let busy = false;

  const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  function fromBase64Url(s) {
    const bin = atob(s.replace(/-/g, '+').replace(/_/g, '/') + '==='.slice((s.length + 3) % 4));
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  function readKey() {
    const h = location.hash.replace(/^#/, '');
    if (!h) return null;
    try {
      const k = fromBase64Url(h);
      return k.length === nacl.secretbox.keyLength ? k : null;
    } catch (e) {
      return null;
    }
  }

  function problem(title, text) {
    els.problemTitle.textContent = title;
    els.problemText.textContent = text;
    els.problem.hidden = !title;
  }

  function setEnabled(on) {
    for (const b of [els.takeBtn, els.chooseBtn, els.againBtn]) b.classList.toggle('off', !on);
    for (const i of [els.take, els.choose, els.again]) i.disabled = !on;
  }

  // ---- the list of pages sent ----

  function addItem(file, again) {
    const li = document.createElement('li');
    li.className = 'item';
    const thumb = document.createElement('canvas');
    thumb.className = 'thumb';
    thumb.width = 84;
    thumb.height = 112;
    const main = document.createElement('div');
    main.className = 'item-main';
    const name = document.createElement('span');
    name.className = 'item-name';
    const bar = document.createElement('span');
    bar.className = 'bar';
    const fill = document.createElement('span');
    fill.className = 'fill';
    bar.appendChild(fill);
    main.append(name, bar);
    const state = document.createElement('span');
    state.className = 'item-state';
    li.append(thumb, main, state);
    els.sent.appendChild(li);
    els.sentLabel.hidden = false;

    guessN = Math.max(guessN, lastN) + 1;
    const item = { file, again, li, thumb, name, fill, state, n: 0 };
    name.textContent = 'Page ' + guessN;
    setItem(item, 'Waiting', 0);
    queue.push(item);
    pump();
  }

  function setItem(item, text, percent, kind) {
    item.state.textContent = text;
    item.fill.style.width = Math.max(0, Math.min(100, percent)) + '%';
    item.li.classList.toggle('done', kind === 'done');
    item.li.classList.toggle('failed', kind === 'failed');
  }

  function failItem(item, text, canRetry) {
    setItem(item, text, 100, 'failed');
    if (!canRetry || ended) return;
    item.state.append(' · ');
    const retry = document.createElement('button');
    retry.type = 'button';
    retry.className = 'retry';
    retry.textContent = 'Try again';
    retry.addEventListener('click', () => {
      if (ended) return;
      setItem(item, 'Waiting', 0);
      queue.push(item);
      pump();
    });
    item.state.appendChild(retry);
  }

  // One page at a time, in the order taken
  async function pump() {
    if (busy || ended || !queue.length) return;
    busy = true;
    const item = queue.shift();
    try {
      await send(item);
    } catch (e) {
      failItem(item, 'Didn’t send', true);
    }
    busy = false;
    pump();
  }

  // ---- getting a photo ready, locking it, sending it ----

  function loadImage(url) {
    return new Promise((resolve, reject) => {
      const img = new Image();
      img.onload = () => resolve(img);
      img.onerror = () => reject(new Error('not an image this browser can show'));
      img.src = url;
    });
  }

  function drawThumb(canvas, img) {
    const ctx = canvas.getContext('2d');
    const s = Math.max(canvas.width / img.naturalWidth, canvas.height / img.naturalHeight);
    const w = img.naturalWidth * s, h = img.naturalHeight * s;
    ctx.drawImage(img, (canvas.width - w) / 2, (canvas.height - h) / 2, w, h);
  }

  async function prepare(item) {
    const url = URL.createObjectURL(item.file);
    try {
      let img = null;
      try {
        img = await loadImage(url);
      } catch (e) {
        img = null;
      }
      // One the browser can't show (it happens with some phones' own
      // formats) goes as it is; Zirah Reader may still read it
      if (!img || !img.naturalWidth) return new Uint8Array(await item.file.arrayBuffer());
      drawThumb(item.thumb, img);
      // Browsers draw a photo the right way up (from what the camera wrote
      // in it); the copy has it upright, and nothing else from the camera
      const scale = Math.min(1, MAX_SIDE / Math.max(img.naturalWidth, img.naturalHeight));
      const canvas = document.createElement('canvas');
      canvas.width = Math.max(1, Math.round(img.naturalWidth * scale));
      canvas.height = Math.max(1, Math.round(img.naturalHeight * scale));
      const ctx = canvas.getContext('2d');
      ctx.imageSmoothingQuality = 'high';
      ctx.drawImage(img, 0, 0, canvas.width, canvas.height);
      const blob = await new Promise((resolve) => canvas.toBlob(resolve, 'image/jpeg', QUALITY));
      canvas.width = canvas.height = 0;   // phones are short of memory for big canvases
      if (!blob) return new Uint8Array(await item.file.arrayBuffer());
      return new Uint8Array(await blob.arrayBuffer());
    } finally {
      URL.revokeObjectURL(url);
    }
  }

  function upload(body, item) {
    return new Promise((resolve) => {
      const xhr = new XMLHttpRequest();
      xhr.open('POST', base + '/page' + (item.again ? '?again=' + item.again : ''));
      xhr.setRequestHeader('Content-Type', 'application/octet-stream');
      xhr.timeout = 10 * 60 * 1000;
      xhr.upload.onprogress = (e) => {
        if (e.lengthComputable) setItem(item, 'Sending', 12 + 86 * (e.loaded / e.total));
      };
      xhr.onload = () => {
        let json = null;
        try {
          json = JSON.parse(xhr.responseText);
        } catch (e) {
          json = null;
        }
        resolve({ status: xhr.status, json });
      };
      xhr.onerror = xhr.ontimeout = xhr.onabort = () => resolve({ status: 0, json: null });
      xhr.send(body);
    });
  }

  async function send(item) {
    setItem(item, 'Getting ready', 3);
    const photo = await prepare(item);
    setItem(item, 'Locking', 8);
    const nonce = nacl.randomBytes(nacl.secretbox.nonceLength);
    const box = nacl.secretbox(photo, nonce, key);
    const body = new Uint8Array(nonce.length + box.length);
    body.set(nonce, 0);
    body.set(box, nonce.length);
    setItem(item, 'Sending', 12);
    for (let tries = 0; ; tries++) {
      const r = await upload(body, item);
      if (r.status === 200 && r.json && r.json.n) {
        item.n = r.json.n;
        lastN = Math.max(lastN, item.n);
        item.name.textContent = 'Page ' + item.n;
        setItem(item, 'Sent', 100, 'done');
        return;
      }
      if (r.status === 503 && tries < 20) {   // another page is still coming in
        setItem(item, 'Waiting', 12);
        await sleep(1500);
        continue;
      }
      if (r.status === 429 && r.json && r.json.full) return failItem(item, 'That’s as many pages as one code takes', false);
      if (r.status === 429 && tries < 3) {
        setItem(item, 'Waiting', 12);
        await sleep(10000);
        continue;
      }
      if (r.status === 404) {   // the code is gone (stopped, or a new one)
        end();
        return failItem(item, 'Not sent', false);
      }
      if (r.status === 413) return failItem(item, 'Too big to send', false);
      if (r.status === 0) return failItem(item, 'Couldn’t reach the computer', true);
      return failItem(item, 'Didn’t send', true);
    }
  }

  // ---- notes from the computer, and the end ----

  function showNote(note) {
    const label = String(note.label || ('Page ' + note.page));
    els.noteTitle.textContent = 'Take ' + label.charAt(0).toLowerCase() + label.slice(1) + ' again';
    againFor = note.page | 0;
    els.note.hidden = false;
  }

  function end() {
    if (ended) return;
    ended = true;
    setEnabled(false);
    els.note.hidden = true;
    problem('Scanning ended on the computer', 'To send more pages, show a new code in Zirah Reader and scan it with this phone.');
    while (queue.length) failItem(queue.shift(), 'Not sent', false);
  }

  // The computer answers when it has a note for the phone, or after a while
  // with nothing; it also says when scanning has ended there
  async function watch() {
    let fails = 0;
    while (!ended) {
      let r = null, j = null;
      try {
        r = await fetch(base + '/notes?after=' + noteAfter, { cache: 'no-store' });
        if (r.status === 404) return end();
        if (r.ok) j = await r.json();
      } catch (e) {
        j = null;
      }
      if (!j) {
        fails++;
        if (fails >= 3 && !unreachable) {
          unreachable = true;
          problem('Can’t reach the computer', 'Check that this phone is on the same Wi-Fi as the computer. This page keeps trying.');
        }
        await sleep(Math.min(15000, 2000 * fails));
        continue;
      }
      fails = 0;
      if (unreachable) {
        unreachable = false;
        problem('', '');
      }
      for (const note of j.notes || []) {
        noteAfter = Math.max(noteAfter, note.id | 0);
        showNote(note);
      }
      if (j.open === false) return end();
    }
  }

  async function hello() {
    try {
      const r = await fetch(base + '/hello', { method: 'POST', cache: 'no-store' });
      if (r.status === 404) return end();
      const j = await r.json();
      if (typeof j.pages === 'number') lastN = Math.max(lastN, j.pages);
      if (j.open === false) end();
    } catch (e) {
      // watch() says so when the computer can't be reached
    }
  }

  // ---- start ----

  if (typeof nacl === 'undefined') {
    setEnabled(false);
    return problem('This page didn’t load properly', 'Scan the code in Zirah Reader again.');
  }
  key = readKey();
  if (!key) {
    setEnabled(false);
    return problem('This page needs the code’s key',
      'Scan the code in Zirah Reader again with this phone’s camera, and use the page that opens.');
  }

  const taken = (input, again) => () => {
    const files = Array.from(input.files || []);
    input.value = '';
    for (const f of files) addItem(f, again ? againFor : 0);
    if (again && files.length) els.note.hidden = true;
  };
  els.take.addEventListener('change', taken(els.take, false));
  els.choose.addEventListener('change', taken(els.choose, false));
  els.again.addEventListener('change', taken(els.again, true));
  els.noteClose.addEventListener('click', () => { els.note.hidden = true; });

  hello();
  watch();
})();
