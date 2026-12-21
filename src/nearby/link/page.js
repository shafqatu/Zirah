// Nearby Share's page on the phone. The computer locks everything it sends
// with nacl.secretbox (XSalsa20-Poly1305) under the key in this page's "#k="
// part, which browsers never send over the network: GET <base>/list and
// <base>/f/<file>/<piece> each answer a 24-byte nonce followed by the box.
// Files come in 1 MiB pieces, are opened here, and saved with the browser's
// own download.
(function () {
  'use strict';
  const base = document.body.dataset.base;
  const $ = (id) => document.getElementById(id);
  let key = null;

  function problem(title, text) {
    $('problem-title').textContent = title;
    $('problem-text').textContent = text;
    $('problem').hidden = false;
  }
  function readKey() {
    const m = /(?:^|&)k=([A-Za-z0-9_-]+)/.exec(location.hash.replace(/^#/, ''));
    if (!m) return null;
    const b64 = m[1].replace(/-/g, '+').replace(/_/g, '/');
    const bin = atob(b64 + '==='.slice((b64.length + 3) % 4));
    const k = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) k[i] = bin.charCodeAt(i);
    return k.length === nacl.secretbox.keyLength ? k : null;
  }
  async function fetchOpen(path) {
    const r = await fetch(base + path, { cache: 'no-store', credentials: 'omit' });
    if (!r.ok) throw new Error(r.status === 404 ? 'gone' : 'http ' + r.status);
    const all = new Uint8Array(await r.arrayBuffer());
    const nonce = all.subarray(0, nacl.secretbox.nonceLength);
    const box = all.subarray(nacl.secretbox.nonceLength);
    const plain = nacl.secretbox.open(box, nonce, key);
    if (!plain) throw new Error('locked');
    return plain;
  }
  // As Zirah's Files words sizes: SI units, one decimal under 10
  function sizeWords(b) {
    if (b < 1000) return b === 1 ? '1 byte' : b + ' bytes';
    const units = ['kB', 'MB', 'GB', 'TB'];
    let u = -1;
    while (b >= 999.5 && u < 3) { b /= 1000; u++; }
    return b.toFixed(b < 9.95 ? 1 : 0) + ' ' + units[u];
  }
  function glyph(mime) {
    if (/^image\//.test(mime)) return 'M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4';
    if (/^video\//.test(mime)) return 'M4 6h16v12H4z M10 9.5l5 2.5-5 2.5z';
    return 'M6 3h9l4 4v14H6z M14 3v5h5';
  }
  function row(f) {
    const li = document.createElement('li');
    li.className = 'file';
    const kind = document.createElement('div');
    kind.className = 'kind';
    kind.innerHTML = '<svg viewBox="0 0 24 24" aria-hidden="true"><path></path></svg>';
    kind.querySelector('path').setAttribute('d', glyph(f.mime || ''));
    const what = document.createElement('div');
    what.className = 'what';
    const name = document.createElement('div'); name.className = 'name'; name.textContent = f.name;
    const size = document.createElement('div'); size.className = 'size'; size.textContent = sizeWords(f.size);
    const bar = document.createElement('div'); bar.className = 'bar'; bar.hidden = true;
    const fill = document.createElement('span'); bar.appendChild(fill);
    what.append(name, size, bar);
    const btn = document.createElement('button');
    btn.className = 'btn'; btn.type = 'button'; btn.textContent = 'Download';
    btn.addEventListener('click', async () => {
      btn.disabled = true; bar.hidden = false;
      try {
        const parts = [];
        for (let c = 0; c < f.chunks; c++) {
          parts.push(await fetchOpen('/f/' + f.i + '/' + c));
          fill.style.width = Math.round(100 * (c + 1) / f.chunks) + '%';
        }
        const url = URL.createObjectURL(new Blob(parts, { type: f.mime || 'application/octet-stream' }));
        const a = document.createElement('a');
        a.href = url; a.download = f.name; document.body.appendChild(a); a.click(); a.remove();
        setTimeout(() => URL.revokeObjectURL(url), 60000);
        btn.textContent = 'Saved'; size.textContent = sizeWords(f.size) + ' · in your downloads';
      } catch (e) {
        btn.disabled = false; btn.textContent = 'Try again';
        problem('It didn’t come through', e.message === 'gone' ? 'The computer stopped sharing. Ask for a new code.' : 'Try again, on the same Wi-Fi as the computer.');
      }
    });
    li.append(kind, what, btn);
    return li;
  }
  async function start() {
    key = readKey();
    if (!key) return problem('This page needs the code’s key', 'Open it by pointing the camera at the code on the computer.');
    try {
      const list = JSON.parse(new TextDecoder().decode(await fetchOpen('/list')));
      $('sub').textContent = list.files.length === 1 ? 'is sharing a file with you' : 'is sharing ' + list.files.length + ' files with you';
      for (const f of list.files) $('files').appendChild(row(f));
    } catch (e) {
      problem('Nothing to show', e.message === 'gone' ? 'The computer stopped sharing. Ask for a new code.' : 'The code’s key doesn’t open this. Point the camera at the code again.');
    }
  }
  start();
})();
