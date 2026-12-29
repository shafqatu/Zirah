// A stand-in for the Rust engine, used only when ui/index.html is opened in
// an ordinary browser (to look at the window and its themes). In the app,
// window.__TAURI__ exists and this does nothing.
//
//   index.html?theme=Gel&computer=Windows&go=Confirm   (go=Secure%20Boot: the guide after Done)
//   &iso=1 another system's ISO (UEFI), &iso=bios (BIOS only), &iso=short (cut
//   short), &iso=dvd (made only for DVDs: refused), &iso=zirah a Zirah .iso
//   with its signed list (as 0.9.12 on are), &iso=zirahshort one cut short
//   Split images and downloads:
//   &parts=3 a .zst in parts, &signed=1 with Zirah's signed list beside it,
//   &downloaded=1 in Downloads/Zirah, &pre=0.41 its check held at 41%,
//   &missing=1 a part missing; &dl=offer|resume|fake (a release to download;
//   fake: its list isn't signed), &dlgo=0.78 the download held at 78%,
//   &arch=arm64 this computer's kind, &beta=1 a beta ("Zirah 0.9 Beta"),
//   &dlold=1 a release from before the .iso (a .raw.zst in parts),
//   &from=sf GitHub didn't answer, so everything comes from SourceForge
//   (else x86-64's .iso is on SourceForge as GitHub can't hold it, arm64's
//   on GitHub)
'use strict';
(function () {
  if (window.__TAURI__) return;
  const q = new URLSearchParams(location.search);
  const listeners = {};
  const emit = (name, payload) => (listeners[name] || []).forEach((cb) => cb(payload));
  const GB = 1e9;
  const now = Math.floor(Date.now() / 1000);
  const computer = q.get('computer') || 'macOS';
  const ids = {
    macOS: [['disk4', 'disk4', 'disk4'], ['disk5', 'disk5', 'disk5'], ['disk6', 'disk6', 'disk6'], ['disk7', 'disk7', 'disk7']],
    Windows: [['2', 'Disk 2', 'Disk 2 · E:'], ['3', 'Disk 3', 'Disk 3'], ['4', 'Disk 4', 'Disk 4'], ['5', 'Disk 5', 'Disk 5 · G:']],
    Linux: [['sdb', 'sdb', '/dev/sdb'], ['sdc', 'sdc', '/dev/sdc'], ['mmcblk0', 'mmcblk0', '/dev/mmcblk0'], ['sdd', 'sdd', '/dev/sdd']]
  }[computer];
  const mount = (letter, unix) => (computer === 'Windows' ? letter + '\\' : unix);
  const disks = q.get('nostick') ? [] : [
    { name: 'USB DISK 3.0', size: 31.0 * GB, bus: 'USB', volumes: [{ device: 'p1', label: 'BACKUP', fs: 'FAT32', size: 31 * GB, used: 9.8 * GB, mount: mount('E:', '/Volumes/BACKUP') }] },
    { name: 'Flash Disk', size: 15.5 * GB, bus: 'USB', volumes: [] },
    { name: 'SD card', size: 0.98 * GB, bus: 'SD card', volumes: [] },
    { name: 'Backup Drive', size: 2000 * GB, bus: 'USB', volumes: [{ device: 'p4', label: 'Backups', fs: 'exFAT', size: 2000 * GB, used: 1200 * GB, mount: mount('G:', '/Volumes/Backups') }] }
  ].map((d, i) => ({ ...d, id: ids[i][0], shortName: ids[i][1], displayId: ids[i][2], fingerprint: 'mock' + i, test: false }));
  const image = {
    path: '/Users/alex/zirah/out/x86-64-hardware/zirah_0.0.1.raw', fileName: 'zirah_0.0.1.raw', compression: 'none',
    fileSize: 5097881600, size: 5097881600, stickNeed: 6172672000, built: now - 7200, zirah: true, arch: 'x86_64', incomplete: !!q.get('incomplete'),
    gpt: { sectorSize: 512, diskBytes: q.get('incomplete') ? 5097881600 * 2 : 5097881600, partitions: [] },
    newerBuild: q.get('older') ? { path: '/Users/alex/zirah/out/x86-64/zirah_0.0.1.raw', built: now - 600 } : null
  };
  const isoArg = q.get('iso');
  if (isoArg) {
    const size = 3_976_200_192;
    Object.assign(image, {
      path: '/Users/alex/Downloads/example-linux-24.04-desktop-amd64.iso', fileName: 'example-linux-24.04-desktop-amd64.iso',
      fileSize: isoArg === 'short' ? 2_147_483_648 : size, size: isoArg === 'short' ? 2_147_483_648 : size, stickNeed: 0, built: now - 86400 * 40,
      zirah: false, arch: null, incomplete: isoArg === 'short', newerBuild: null,
      gpt: isoArg === 'bios' ? null : { sectorSize: 512, diskBytes: size, partitions: [] },
      iso: { label: 'Example Linux 24.04 amd64', volumeBytes: size, usbReady: true, uefi: isoArg !== 'bios' }
    });
  }
  const DOWNLOADS = computer === 'Windows' ? 'C:\\Users\\alex\\Downloads\\Zirah' : '/Users/alex/Downloads/Zirah';
  const BETA = !!q.get('beta');
  const V = BETA ? '0.9.0' : '0.22.0';
  const sep = computer === 'Windows' ? '\\' : '/';
  // A Zirah .iso: the ISO 9660 part in front of the ESP, /usr last and grown
  // to 4 GiB on the stick's first start, then 1 GiB or more for the data.
  function zirahIso(arch, downloaded, short) {
    const size = arch === 'arm64' ? 1_893_200_000 : 2_148_500_000;
    const name = `zirah_${V}_${arch}.iso`;
    const path = (downloaded ? DOWNLOADS + sep + V + sep : computer === 'Windows' ? 'C:\\Users\\alex\\Downloads\\' : '/Users/alex/Downloads/') + name;
    const has = short ? 1_310_720_000 : size;
    return {
      path, fileName: name, compression: 'none', fileSize: has, size: has, stickNeed: 5_465_178_112, built: now - 86400,
      zirah: true, arch: arch === 'arm64' ? 'arm64' : 'x86_64', incomplete: !!short, newerBuild: null, parts: [],
      gpt: { sectorSize: 512, diskBytes: size, partitions: [] },
      iso: { label: `ZIRAH_${V.replace(/\./g, '_')}_${arch.replace('-', '_').toUpperCase()}`, volumeBytes: 96_468_992, usbReady: true, uefi: true },
      listed: { version: V, name: BETA ? 'Zirah 0.9 Beta' : 'Zirah 0.22', stage: BETA ? 'beta' : null, arch, built: now - 86400, signed: true, rawSize: size, rawSha256: 'c'.repeat(64), files: [{ path, name, size }] },
      precheck: 'hashes'
    };
  }
  if (isoArg === 'zirah' || isoArg === 'zirahshort') Object.assign(image, zirahIso('x86-64', !!q.get('downloaded'), isoArg === 'zirahshort'));
  const partsArg = q.get('parts');
  if (partsArg) {
    const n = Number(partsArg);
    const zst = 2_470_000_000;
    const dir = q.get('downloaded') ? DOWNLOADS + (computer === 'Windows' ? `\\${V}\\` : `/${V}/`) : (computer === 'Windows' ? 'C:\\Users\\alex\\Downloads\\' : '/Users/alex/Downloads/');
    const parts = Array.from({ length: n }, (_, i) => {
      const name = `zirah_${V}_x86-64.raw.zst.${String(i + 1).padStart(3, '0')}`;
      return { path: dir + name, name, size: i < n - 1 ? 1_073_741_824 : zst - (n - 1) * 1_073_741_824 };
    });
    const signed = !!q.get('signed');
    Object.assign(image, {
      path: parts[0].path, fileName: `zirah_${V}_x86-64.raw.zst`, compression: 'zstd',
      fileSize: zst, size: 9_663_676_416, stickNeed: 10_738_466_816, built: now - 86400, parts,
      listed: signed || q.get('beta') ? { version: BETA ? '0.9.0' : '0.22.0', name: BETA ? 'Zirah 0.9 Beta' : 'Zirah 0.22', stage: BETA ? 'beta' : null, arch: 'x86-64', built: now - 86400, signed, rawSize: 9_663_676_416, rawSha256: 'a'.repeat(64), files: parts } : null,
      precheck: signed || BETA ? 'hashes' : 'unpack',
      gpt: { sectorSize: 512, diskBytes: 9_663_676_416, partitions: [] }
    });
  }
  const preAt = q.get('pre') ? parseFloat(q.get('pre')) : null;
  function precheck(path) {
    const total = image.precheck === 'hashes' ? image.fileSize : image.size;
    let done = 0;
    const t = setInterval(() => {
      done = Math.min(total, done + total / 12);
      if (preAt !== null && done / total >= preAt) {
        clearInterval(t);
        return emit('usb-precheck', { type: 'progress', path, done: preAt * total, total });
      }
      emit('usb-precheck', { type: 'progress', path, done, total });
      if (done >= total) {
        clearInterval(t);
        emit('usb-precheck', { type: 'passed', path });
      }
    }, 60);
  }
  const missing = q.get('missing')
    ? { code: 'partMissing', message: 'A part of this image is missing', detail: 'Found zirah_0.22.0_x86-64.raw.zst.001 and .003, but not .002. Put all the parts in one folder, then choose the first one again. Nothing was erased.' }
    : null;
  const dlArg = q.get('dl'), dlgo = q.get('dlgo');
  const OLD = !!q.get('dlold');
  const SF = q.get('from') === 'sf';
  const place = (name, why) => ({ name, why, words: { release: `From Zirah’s releases on ${name}`, listed: `From ${name}, where Zirah keeps this file`, fallback: `From ${name}, as GitHub didn’t answer` }[why] });
  const isoOf = (arch, size, urls) => ({ name: `zirah_${V}_${arch}.iso`, size, sha256: 'c'.repeat(64), urls });
  const SFURL = `https://downloads.sourceforge.net/project/zirah/v${V}/zirah_${V}_x86-64.iso`;
  const release = {
    version: BETA ? '0.9.0' : '0.22.0', name: BETA ? 'Zirah 0.9 Beta' : 'Zirah 0.22', stage: BETA ? 'beta' : null, tag: BETA ? 'v0.9.0' : 'v0.22.0', built: now - 86400,
    from: SF ? place('SourceForge', 'fallback') : place('GitHub', 'release'),
    sources: OLD || SF ? { 'x86-64': SF ? place('SourceForge', 'fallback') : place('GitHub', 'release'), arm64: SF ? place('SourceForge', 'fallback') : place('GitHub', 'release') }
      : { 'x86-64': place('SourceForge', 'listed'), arm64: place('GitHub', 'release') },
    images: [
      { version: '0.22.0', arch: 'x86-64', built: now - 86400, raw: { size: 5_838_471_168 }, zst: { size: 1_380_000_000 }, parts: [{ size: 1_073_741_824 }, { size: 306_258_176 }], iso: OLD ? null : isoOf('x86-64', 2_148_500_000, [SFURL]) },
      { version: '0.22.0', arch: 'arm64', built: now - 86400, raw: { size: 5_100_000_000 }, zst: { size: 1_210_000_000 }, parts: [{ size: 1_073_741_824 }, { size: 136_258_176 }], iso: OLD ? null : isoOf('arm64', 1_893_200_000, []) }
    ]
  };
  function download(arch) {
    const img = release.images.find((i) => i.arch === arch);
    const total = img.iso ? img.iso.size : img.zst.size;
    const parts = img.iso ? 1 : 2;
    let done = dlArg === 'resume' ? 640_000_000 : 0;
    emit('usb-download', { type: 'stage', stage: 'list' });
    setTimeout(() => {
      emit('usb-download', { type: 'stage', stage: 'downloading' });
      emit('usb-download', { type: 'source', ...release.sources[arch] });
      const t = setInterval(() => {
        if (dlCancelled) {
          clearInterval(t);
          return emit('usb-download', { type: 'failed', code: 'cancelled', message: 'The download was stopped. What’s downloaded stays, and it carries on from there next time.' });
        }
        done = Math.min(total, done + 0.06 * GB);
        const at = dlgo ? parseFloat(dlgo) : null;
        if (at !== null && done / total >= at) {
          clearInterval(t);
          done = at * total;
        }
        emit('usb-download', { type: 'progress', done, total, rate: 11_800_000, part: parts > 1 && done > 1_073_741_824 ? 2 : 1, parts });
        if (done >= total) {
          clearInterval(t);
          emit('usb-download', { type: 'stage', stage: 'checking' });
          // What was downloaded is then chosen, as in the app.
          if (img.iso) Object.assign(image, zirahIso(arch, true, false), { downloaded: true });
          setTimeout(() => emit('usb-download', { type: 'done', path: img.iso ? image.path : DOWNLOADS + `/${V}/zirah_${V}_x86-64.raw.zst.001` }), 800);
        }
      }, 120);
    }, 500);
  }
  let dlCancelled = false;
  const dvd = isoArg === 'dvd'
    ? { code: 'notForUsb', message: 'This ISO can’t start a computer from a USB stick', detail: 'It was made for DVDs: it has no partition table of its own, so a PC won’t start from a stick holding a copy of it. Windows install discs are like this; they need a tool that copies their files onto the stick instead.' }
    : null;
  let timer = null;
  let cancelled = false;
  const holdArg = q.get('hold');
  const hold = holdArg ? { stage: holdArg.startsWith('v') ? 'verifying' : 'writing', at: parseFloat(holdArg.replace(/^v/, '')) } : null;
  function play(job) {
    const total = image.size;
    const steps = [['stage', 'permission', 1200], ['stage', 'preparing', 500], ['stage', 'writing', 0]];
    let t = 0;
    cancelled = false;
    steps.forEach(([type, stage, wait]) => { t += wait; setTimeout(() => !cancelled && emit('usb-write', { type, stage }), t); });
    let done = 0;
    let stage = 'writing';
    setTimeout(() => {
      timer = setInterval(() => {
        if (cancelled) {
          clearInterval(timer);
          return emit('usb-write', stage === 'verifying'
            ? { type: 'done', sha256: 'f'.repeat(64), bytes: total, verified: false, diskName: job.disk.name }
            : { type: 'failed', code: 'cancelled', message: 'Writing was stopped. The stick won’t start a PC until it’s written again.' });
        }
        done = Math.min(total, done + (stage === 'writing' ? 0.12 : 0.3) * GB);
        emit('usb-write', { type: 'progress', stage, done, total, rate: stage === 'writing' ? 38e6 : 92e6 });
        // ?hold=0.64 stops writing at 64%; ?hold=v0.4 stops checking at 40%.
        if (hold && stage === hold.stage && done / total >= hold.at) return clearInterval(timer);
        if (done >= total) {
          if (stage === 'writing') {
            stage = 'verifying';
            done = 0;
            emit('usb-write', { type: 'stage', stage });
          } else {
            clearInterval(timer);
            emit('usb-write', { type: 'stage', stage: 'ejecting' });
            setTimeout(() => emit('usb-write', q.get('fail')
              ? { type: 'failed', code: 'mismatch', message: 'At 1.2 GB, what was read back differs from what was written. The stick may be worn out, or a fake that reports more space than it has.', detail: 'first difference in the 4 MiB block at byte 1182793728 (block 282)', offset: 1182793728 }
              : { type: 'done', sha256: '4e1f9a075c2d18b37a0c3f1e9b2d4c6a8e0f1a2b3c4d5e6f70a9e63bdc21e7f44'.slice(0, 64), bytes: total, verified: true, diskName: job.disk.name }), 600);
          }
        }
      }, 120);
    }, t + 200);
  }
  window.ZirahMock = {
    invoke: async (cmd, args) => {
      switch (cmd) {
        case 'app_info': return { version: '0.3.0', computer, theme: q.get('theme') || 'Frosted', releases: !!(dlArg || dlgo), arch: q.get('arch') || 'x86-64', downloads: DOWNLOADS, autotest: null };
        case 'inspect_image': if (dvd) throw dvd; if (missing) throw missing; return JSON.parse(JSON.stringify(image));
        case 'start_precheck': precheck(args.path); return null;
        case 'release_info':
          if (dlArg === 'fake') throw { code: 'notSigned', message: 'This download isn’t signed by Zirah', detail: 'Its list of files doesn’t carry Zirah’s two signatures. None of it was used and nothing was erased. Someone may be handing out a copy that isn’t Zirah’s. Try again later.' };
          return { release, pending: dlArg === 'resume' ? [{ version: V, arch: q.get('arch') || 'x86-64', done: 640_000_000, total: OLD ? 1_380_000_000 : release.images.find((i) => i.arch === (q.get('arch') || 'x86-64')).iso.size, folder: DOWNLOADS + '/' + V }] : [] };
        case 'start_download': dlCancelled = false; download(args.arch); return null;
        case 'cancel_download': dlCancelled = true; return null;
        case 'delete_download': return null;
        case 'list_disks': return disks;
        case 'start_write': play(args.job); return null;
        case 'cancel_write': cancelled = true; return null;
        default: return null;
      }
    },
    listen: (name, cb) => { (listeners[name] = listeners[name] || []).push(cb); },
    chooseFile: async () => image.path,
    win: { close: () => {}, minimize: () => {} }
  };

  // ?go=Screen walks there through the real buttons.
  const go = q.get('go');
  const click = (act) => { const el = document.querySelector(`[data-act="${act}"]`); if (el) el.click(); };
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  if (dlgo) window.addEventListener('load', async () => { await wait(300); click('dlStart'); });
  if (!go) return;
  window.addEventListener('load', async () => {
    await wait(300);
    if (go === 'Image') return;
    click('choose');
    await wait(300);
    if (go === 'Image ready') return;
    click('toStick');
    await wait(400);
    if (go === 'Stick' || go === 'No stick') return;
    click('pick');
    click('toConfirm');
    await wait(200);
    const input = document.getElementById('usb-confirm');
    const typed = q.get('typed');
    input.value = typed === null ? input.parentElement.parentElement.querySelector('label span').textContent : typed;
    input.dispatchEvent(new Event('input', { bubbles: true }));
    if (go === 'Confirm') return;
    click('write');
    const until = { Permission: 300, Writing: 4500, Verifying: 7000, Done: 17000, 'Secure Boot': 17000, Problem: 17000 }[go] || 0;
    await wait(until);
    if (go === 'Secure Boot') click('sbGuide');
  });
})();
