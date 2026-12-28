#!/usr/bin/env python3
"""Ludo's five short sounds, made here from sine waves and a little noise (no
recordings, no outside samples): the dice rolling, a piece coming out, a piece
sent home, a piece reaching home, and the game won.

    python3 -I make-sounds.py [OUTDIR]   # writes roll/step/sent/home/win.wav (22.05 kHz, mono, 16 bit)

The .wav files are kept in the tree (QML's SoundEffect plays WAV only; about
70 KB together); this script is how they were made, so they can be made again.
"""
import array
import math
import os
import random
import sys
import wave

RATE = 22050
TAU = 2 * math.pi
random.seed(81)


def blank(seconds):
    return [0.0] * int(seconds * RATE)


def tone(buf, start, hz, length, level=0.5, decay=0.12, attack=0.004, bend=0.0):
    s0 = int(start * RATE)
    phase = 0.0
    for i in range(min(len(buf) - s0, int(length * RATE))):
        t = i / RATE
        env = min(1.0, t / attack) * math.exp(-t / decay)
        phase += TAU * hz * (1 + bend * t) / RATE
        buf[s0 + i] += level * env * (math.sin(phase) + 0.25 * math.sin(2 * phase))


def click(buf, start, level=0.5, length=0.018, hz=1900):
    """A small hard tap: a short burst of filtered noise on a high sine."""
    s0 = int(start * RATE)
    last = 0.0
    for i in range(min(len(buf) - s0, int(length * RATE))):
        t = i / RATE
        env = math.exp(-t / (length / 4))
        last = 0.6 * last + 0.4 * random.uniform(-1, 1)
        buf[s0 + i] += level * env * (0.7 * last + 0.5 * math.sin(TAU * hz * t))


def write(path, buf):
    peak = max(1e-9, max(abs(x) for x in buf))
    scale = 0.85 * 32767 / peak
    data = array.array("h", (int(max(-32767, min(32767, x * scale))) for x in buf))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(data.tobytes())


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    # The dice: a few taps on the table, closer together as it settles
    b = blank(0.42)
    t = 0.0
    for k, gap in enumerate([0.07, 0.06, 0.055, 0.045, 0.04, 0.035]):
        click(b, t, 0.9 - k * 0.1, hz=1500 + 250 * random.random())
        t += gap
    write(os.path.join(out, "roll.wav"), b)
    # A piece out of the yard: a soft wooden knock and a little lift
    b = blank(0.22)
    click(b, 0, 0.6, 0.03, 900)
    tone(b, 0.01, 520, 0.2, 0.5, 0.06, bend=0.6)
    write(os.path.join(out, "step.wav"), b)
    # Sent home: a quick fall
    b = blank(0.42)
    tone(b, 0, 660, 0.4, 0.6, 0.16, bend=-1.4)
    click(b, 0, 0.4, 0.02, 1200)
    write(os.path.join(out, "sent.wav"), b)
    # Home: two notes up
    b = blank(0.5)
    tone(b, 0, 659.3, 0.3, 0.5, 0.12)
    tone(b, 0.11, 987.8, 0.38, 0.55, 0.16)
    write(os.path.join(out, "home.wav"), b)
    # The game won: a short rising run
    b = blank(1.1)
    for k, hz in enumerate([523.3, 659.3, 784.0, 1046.5]):
        tone(b, k * 0.11, hz, 0.7, 0.5, 0.2 if k < 3 else 0.35)
    write(os.path.join(out, "win.wav"), b)


if __name__ == "__main__":
    main()
