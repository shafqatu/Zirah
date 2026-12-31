// Zirah Remote's sound (src/remote/CONTRACT.md "Sound and the microphone";
// the line's sound.rs): the Zirah's sound played on this computer, and this
// computer's microphone on the Zirah when the person asks, each time.
//
// Both are Opus packets of 20 ms in datagrams (8 bytes of header: u8 kind,
// u8 flags (bit 0: the packet before is here too, after this one), u16
// length, u32 number counting up from 1), decoded and encoded with WebCodecs'
// AudioDecoder and AudioEncoder. The sound plays about 60 ms behind what came
// (the jitter it rides out); the microphone goes at 32 kbit/s, mono, with
// this webview's echo cancelling, so the Zirah's own sound playing here isn't
// sent back to it.
'use strict';
window.ZirahSound = (function () {
  const SOUND = 0x75;
  const HEADER = 8;
  const MOST_OPUS = 1275;
  const AHEAD = 0.06;       // seconds held back
  const MOST_AHEAD = 0.16;  // more than this waiting: one dropped, to catch up
  const RATE = 48000;
  const FRAME = 960;        // 20 ms at 48 kHz

  const AC = window.AudioContext || window.webkitAudioContext;
  let ctx = null;
  function context() {
    if (!ctx && AC) {
      try { ctx = new AC({ sampleRate: RATE, latencyHint: 'interactive' }); } catch (e) {
        try { ctx = new AC(); } catch (e2) { ctx = null; }
      }
    }
    if (ctx && ctx.state === 'suspended') ctx.resume().catch(() => {});
    return ctx;
  }
  // A webview that holds sound back until a click: the first click or key
  // anywhere lets it play
  const wake = () => { if (ctx && ctx.state === 'suspended') ctx.resume().catch(() => {}); };
  document.addEventListener('pointerdown', wake, true);
  document.addEventListener('keydown', wake, true);

  // What this webview can do, asked once at the start (the app tells the line,
  // which offers the Zirah only these)
  const can = { sound: false, mic: false };
  const ready = (async () => {
    try {
      if (AC && typeof AudioDecoder === 'function') {
        can.sound = !!(await AudioDecoder.isConfigSupported({ codec: 'opus', sampleRate: RATE, numberOfChannels: 2 })).supported;
      }
    } catch (e) { /* no */ }
    try {
      if (AC && typeof AudioEncoder === 'function' && navigator.mediaDevices && navigator.mediaDevices.getUserMedia) {
        can.mic = !!(await AudioEncoder.isConfigSupported({ codec: 'opus', sampleRate: RATE, numberOfChannels: 1, bitrate: 32000 })).supported;
      }
    } catch (e) { /* no */ }
    return can;
  })();

  // A datagram of this kind, read as sound.rs reads it (null if it isn't one)
  function read(kind, b) {
    if (b.length < HEADER + 1 || b[0] !== kind || (b[1] & ~1) !== 0) return null;
    const len = (b[2] << 8) | b[3];
    const number = b[4] * 0x1000000 + ((b[5] << 16) | (b[6] << 8) | b[7]);
    if (number === 0 || len === 0 || len > MOST_OPUS || HEADER + len > b.length) return null;
    const opus = b.subarray(HEADER, HEADER + len);
    const rest = b.length - HEADER - len;
    if (b[1] & 1) return rest >= 1 && rest <= MOST_OPUS ? { number, opus, before: b.subarray(HEADER + len) } : null;
    return rest === 0 ? { number, opus, before: null } : null;
  }

  // The Zirah's sound, played here: packet() for each SOUND datagram
  function player() {
    const c = context();
    if (!c || typeof AudioDecoder !== 'function') return null;
    const gain = c.createGain();
    gain.connect(c.destination);
    let dec = null;
    let last = 0;
    let at = 0;
    let broken = false;
    const counts = { played: 0, lost: 0, mended: 0, dropped: 0 };
    function play(data) {
      try {
        const n = data.numberOfFrames;
        const channels = data.numberOfChannels;
        const buf = c.createBuffer(channels, n, data.sampleRate);
        const plane = new Float32Array(n);
        for (let i = 0; i < channels; i++) {
          data.copyTo(plane, { planeIndex: i, format: 'f32-planar' });
          buf.copyToChannel(plane, i);
        }
        const now = c.currentTime;
        if (at < now + 0.005) at = now + AHEAD;   // the first, or after a quiet time
        else if (at > now + MOST_AHEAD) { counts.dropped++; return; }
        const src = c.createBufferSource();
        src.buffer = buf;
        src.connect(gain);
        src.start(at);
        at += buf.duration;
        counts.played++;
      } catch (e) {
        /* one lost */
      } finally {
        data.close();
      }
    }
    function make() {
      dec = new AudioDecoder({ output: play, error: () => { dec = null; broken = true; } });
      dec.configure({ codec: 'opus', sampleRate: RATE, numberOfChannels: 2 });
    }
    function decode(opus, n) {
      try { dec.decode(new EncodedAudioChunk({ type: 'key', timestamp: n * 20000, data: opus })); } catch (e) { /* one lost */ }
    }
    return {
      packet(b) {
        if (broken) return;
        const p = read(SOUND, b);
        if (!p || (last && p.number <= last)) return;   // not one, late, or twice
        if (!dec) make();
        if (last && p.number === last + 2 && p.before) {
          decode(p.before, last + 1);   // the one lost came again with this one
          counts.mended++;
        } else if (last && p.number > last + 1) {
          counts.lost += p.number - last - 1;
        }
        decode(p.opus, p.number);
        last = p.number;
      },
      set muted(m) { gain.gain.value = m ? 0 : 1; },
      get muted() { return gain.gain.value === 0; },
      info() { return { ...counts, playing: !broken && c.state === 'running', held: Math.max(0, Math.round((at - c.currentTime) * 1000)) }; },
      stop() {
        broken = true;
        try { if (dec && dec.state !== 'closed') dec.close(); } catch (e) { /* closed */ }
        try { gain.disconnect(); } catch (e) { /* gone */ }
      }
    };
  }

  // Samples at `from` Hz, as they come, to `push` at 48 kHz (a webview that
  // didn't take 48 kHz for its sound; straight through when it did)
  function resampler(from, push) {
    const step = from / RATE;
    if (step === 1) return (input) => { for (let i = 0; i < input.length; i++) push(input[i]); };
    let t = 1;      // where the next sample falls, counted from the one before this piece
    let tail = 0;   // that one
    return (input) => {
      // (index 0 is the last sample of the piece before, 1… this piece)
      while (t <= input.length) {
        const i = Math.floor(t);
        const a = i === 0 ? tail : input[i - 1];
        const b = i === input.length ? a : input[i];
        push(a + (b - a) * (t - i));
        t += step;
      }
      t -= input.length;
      tail = input[input.length - 1];
    };
  }

  // This computer's microphone: `send(bytes)` for each Opus packet of 20 ms,
  // mono, 32 kbit/s. Resolves once the system let it be opened (it asks the
  // person the first time); rejects if not
  async function microphone(send) {
    const c = context();
    if (!c || typeof AudioEncoder !== 'function') throw new Error('no-encoder');
    const stream = await navigator.mediaDevices.getUserMedia({
      audio: { channelCount: 1, echoCancellation: true, noiseSuppression: true, autoGainControl: true }
    });
    let stopped = false;
    let piece = new Float32Array(FRAME);
    let fill = 0;
    let stamp = 0;
    const enc = new AudioEncoder({
      output: (chunk) => {
        if (stopped) return;
        const b = new Uint8Array(chunk.byteLength);
        chunk.copyTo(b);
        if (b.length && b.length <= MOST_OPUS) send(b);
      },
      error: () => { stopped = true; }
    });
    enc.configure({ codec: 'opus', sampleRate: RATE, numberOfChannels: 1, bitrate: 32000 });
    const push = (s) => {
      piece[fill++] = s;
      if (fill === FRAME) {
        const d = new AudioData({ format: 'f32', sampleRate: RATE, numberOfFrames: FRAME, numberOfChannels: 1, timestamp: stamp, data: piece });
        stamp += 20000;
        // (a slow encoder: a piece dropped, never a growing wait)
        if (!stopped && enc.state === 'configured' && enc.encodeQueueSize < 6) enc.encode(d);
        d.close();
        piece = new Float32Array(FRAME);
        fill = 0;
      }
    };
    const to48 = resampler(c.sampleRate, push);
    const take = (input) => { if (!stopped) to48(input); };
    const source = c.createMediaStreamSource(stream);
    const quiet = c.createGain();
    quiet.gain.value = 0;
    quiet.connect(c.destination);
    let node = null;
    try {
      if (typeof AudioWorkletNode !== 'function' || !c.audioWorklet) throw new Error('no-worklet');
      await c.audioWorklet.addModule('mic-worklet.js');
      node = new AudioWorkletNode(c, 'zirah-mic', { numberOfInputs: 1, numberOfOutputs: 1, channelCount: 1, channelCountMode: 'explicit' });
      node.port.onmessage = (e) => take(e.data);
    } catch (e) {
      // (an older webview: the old way, a little later)
      node = c.createScriptProcessor(1024, 1, 1);
      node.onaudioprocess = (e) => take(e.inputBuffer.getChannelData(0));
    }
    source.connect(node);
    node.connect(quiet);
    return {
      stop() {
        if (stopped) return;
        stopped = true;
        for (const t of stream.getTracks()) t.stop();
        try { source.disconnect(); node.disconnect(); quiet.disconnect(); } catch (e) { /* gone */ }
        if (node.port) node.port.onmessage = null;
        try { if (enc.state !== 'closed') enc.close(); } catch (e) { /* closed */ }
      }
    };
  }

  return { ready, can, player, microphone, read, context, resampler };
})();
