// This computer's microphone, as it comes (sound.js): pieces of about 10 ms
// to the page, which makes Opus of them
'use strict';
class ZirahMic extends AudioWorkletProcessor {
  constructor() {
    super();
    this.piece = new Float32Array(512);
    this.fill = 0;
  }
  process(inputs) {
    const ch = inputs[0] && inputs[0][0];
    if (ch) {
      for (let i = 0; i < ch.length; i++) {
        this.piece[this.fill++] = ch[i];
        if (this.fill === this.piece.length) {
          this.port.postMessage(this.piece);
          this.piece = new Float32Array(512);
          this.fill = 0;
        }
      }
    }
    return true;
  }
}
registerProcessor('zirah-mic', ZirahMic);
