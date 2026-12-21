// The phone's page end to end, in headless Chrome made to look like a phone:
// it opens the helper's page with a key after the #, picks a photo with
// "Choose photos", and times getting it ready and locked, and sending it.
//
//   node phone-e2e.mjs 'http://127.0.0.1:PORT/p/TOKEN#KEY' photo.jpg [out-dir] [upload-mbit]
//
// The helper runs with --test-address 127.0.0.1 (in the Lima VM its port is
// forwarded to the Mac's localhost). upload-mbit throttles the upload like a
// Wi-Fi network would. Needs Node 22 or later (its built-in WebSocket).
import { spawn } from 'node:child_process';
import { mkdtempSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const [url, photo, outDir = '.', mbit = '0'] = process.argv.slice(2);
if (!url || !photo) {
  console.error('node phone-e2e.mjs <url#key> <photo> [out-dir] [upload-mbit]');
  process.exit(2);
}
const chromePath = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const port = 9300 + Math.floor(Math.random() * 500);
const profile = mkdtempSync(join(tmpdir(), 'phone-e2e-'));
const chrome = spawn(chromePath, ['--headless=new', `--remote-debugging-port=${port}`, `--user-data-dir=${profile}`,
  '--no-first-run', '--no-default-browser-check', 'about:blank'], { stdio: 'ignore' });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

let target = null;
for (let i = 0; i < 100 && !target; i++) {
  try {
    const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
    target = list.find((t) => t.type === 'page');
  } catch (e) { /* not up yet */ }
  if (!target) await sleep(100);
}
const ws = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((r) => ws.addEventListener('open', r));
let next = 1;
const waiting = new Map();
const logs = [];
ws.addEventListener('message', (m) => {
  const msg = JSON.parse(m.data);
  if (msg.id && waiting.has(msg.id)) {
    waiting.get(msg.id)(msg);
    waiting.delete(msg.id);
  } else if (msg.method === 'Runtime.consoleAPICalled') {
    logs.push(msg.params.type + ': ' + msg.params.args.map((a) => a.value ?? a.description).join(' '));
  } else if (msg.method === 'Log.entryAdded') {
    logs.push(msg.params.entry.level + ': ' + msg.params.entry.text);
  } else if (msg.method === 'Runtime.exceptionThrown') {
    logs.push('exception: ' + msg.params.exceptionDetails.text + ' ' + (msg.params.exceptionDetails.exception?.description ?? ''));
  }
});
const cmd = (method, params = {}) => new Promise((resolve, reject) => {
  const id = next++;
  waiting.set(id, (msg) => (msg.error ? reject(new Error(method + ': ' + msg.error.message)) : resolve(msg.result)));
  ws.send(JSON.stringify({ id, method, params }));
});
const evaluate = async (expression) => (await cmd('Runtime.evaluate', { expression, returnByValue: true })).result.value;
const shot = async (name) => writeFileSync(join(outDir, name), Buffer.from((await cmd('Page.captureScreenshot', { format: 'png' })).data, 'base64'));

try {
  await cmd('Page.enable');
  await cmd('Runtime.enable');
  await cmd('Log.enable');
  await cmd('DOM.enable');
  await cmd('Network.enable');
  await cmd('Emulation.setDeviceMetricsOverride', { width: 390, height: 844, deviceScaleFactor: 2, mobile: true });
  await cmd('Emulation.setUserAgentOverride', {
    userAgent: 'Mozilla/5.0 (Linux; Android 14; Pixel 8 Build/AP2A.240805.005) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Mobile Safari/537.36',
  });
  // E2E_CPU=4: a phone's slower processor, roughly (Chrome's CPU throttling)
  if (Number(process.env.E2E_CPU) > 1) await cmd('Emulation.setCPUThrottlingRate', { rate: Number(process.env.E2E_CPU) });
  if (Number(mbit) > 0) {
    await cmd('Network.emulateNetworkConditions', { offline: false, latency: 5, downloadThroughput: -1, uploadThroughput: (Number(mbit) * 1e6) / 8 });
  }

  // Without the key: the page says so and sends nothing
  await cmd('Page.navigate', { url: url.split('#')[0] });
  await sleep(1500);
  await shot('phone-no-key.png');
  const noKey = await evaluate("document.getElementById('problem-title').textContent");

  await cmd('Page.navigate', { url: 'about:blank' });   // else only the # changes, and the page stays as it was
  await sleep(300);
  await cmd('Page.navigate', { url });
  for (let i = 0; i < 100 && (await evaluate('document.readyState')) !== 'complete'; i++) await sleep(50);
  await sleep(500);
  await shot('phone-ready.png');

  const { root } = await cmd('DOM.getDocument', { depth: -1 });
  const { nodeId } = await cmd('DOM.querySelector', { nodeId: root.nodeId, selector: '#choose' });
  const t0 = performance.now();
  await cmd('DOM.setFileInputFiles', { nodeId, files: [photo] });
  let sending = 0, sent = 0, state = '';
  while (performance.now() - t0 < 120000) {
    state = await evaluate("(document.querySelector('.item-state') || {}).textContent || ''");
    if (!sending && state.startsWith('Sending')) sending = performance.now();
    if (state.startsWith('Sent') || state.includes('send') || state.includes('reach')) { sent = performance.now(); break; }
    await sleep(10);
  }
  for (const scheme of ['light', 'dark']) {
    await cmd('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: scheme }] });
    await sleep(200);
    await shot(`phone-sent-${scheme}.png`);
  }
  // Optional: shell commands that tell the helper "ask again" and "stop"
  // (E2E_AGAIN_CMD, E2E_STOP_CMD), to see the note and the end on the phone
  for (const [env, file] of [['E2E_AGAIN_CMD', 'phone-note.png'], ['E2E_STOP_CMD', 'phone-ended.png']]) {
    if (!process.env[env]) continue;
    await new Promise((r) => spawn('/bin/sh', ['-c', process.env[env]], { stdio: 'ignore' }).on('exit', r));
    await sleep(1500);
    await shot(file);
  }
  const name = await evaluate("(document.querySelector('.item-name') || {}).textContent || ''");
  const result = {
    noKey, page: name, state,
    readyAndLockedMs: Math.round(sending - t0),
    uploadMs: Math.round(sent - sending),
    totalMs: Math.round(sent - t0),
    uploadMbit: Number(mbit) || 'unthrottled',
    console: logs,
  };
  console.log(JSON.stringify(result, null, 2));
} finally {
  ws.close();
  chrome.kill();
}
