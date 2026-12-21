#!/usr/bin/env python3
"""Zirah Clocks' five alarm sounds, made here from sine waves (no recordings,
no outside samples): Harbour bell, Steel chime, Beacon, Soft rise, Classic bell.
Each is one pass of a few seconds; the agent plays it again and again, softly
at first and louder over the alarm's ramp (src/clocks/agent).

    python3 make-sounds.py OUTDIR      # writes OUTDIR/<name>.wav (48 kHz, mono, 16 bit)
    for f in OUTDIR/*.wav; do ffmpeg -loglevel error -y -i "$f" -c:a libopus -b:a 48k \
        -application audio -f ogg "src/clocks/sounds/$(basename "${f%.wav}").oga"; done

The .oga files are kept in the tree (about 200 KB together); this script is
how they were made, so they can be made again or changed.
"""
import array
import math
import os
import random
import sys
import wave

RATE = 48000
TAU = 2 * math.pi


def blank(seconds):
    return [0.0] * int(seconds * RATE)


def strike(buf, start, base, partials, gain=1.0, attack=0.002):
    """A struck metal body: each partial (ratio, level, decay seconds) a decaying sine."""
    s0 = int(start * RATE)
    for ratio, level, decay in partials:
        hz = base * ratio
        if hz >= RATE / 2 - 1000:
            continue
        n = min(len(buf) - s0, int(decay * 7 * RATE))
        phase = random.random() * TAU
        w = TAU * hz / RATE
        for i in range(n):
            t = i / RATE
            env = math.exp(-t / decay) * (min(1.0, t / attack) if attack > 0 else 1.0)
            buf[s0 + i] += gain * level * env * math.sin(phase + w * i)


def tone(buf, start, length, freqs, gain, attack=0.006, release=0.03, vibrato=0.0):
    s0, n = int(start * RATE), int(length * RATE)
    for hz, level in freqs:
        w = TAU * hz / RATE
        for i in range(min(n, len(buf) - s0)):
            t = i / RATE
            env = min(1.0, t / attack) * min(1.0, (length - t) / release)
            v = math.sin(w * i + vibrato * math.sin(TAU * 5.2 * t))
            buf[s0 + i] += gain * level * env * v


def finish(buf, fade_out=0.08, peak=0.89):
    n = len(buf)
    f = int(fade_out * RATE)
    for i in range(f):
        buf[n - 1 - i] *= i / f
    top = max(abs(x) for x in buf) or 1.0
    return [x * peak / top for x in buf]


# A large bell's partials (hum, prime, tierce, quint, nominal and above), each with its own decay
BELL = [(0.5, 0.55, 1.9), (1.0, 0.9, 1.3), (1.19, 0.5, 0.9), (1.5, 0.35, 0.8), (2.0, 0.7, 0.75),
        (2.52, 0.3, 0.45), (3.01, 0.22, 0.35), (4.1, 0.12, 0.22), (5.4, 0.06, 0.15)]


def harbour_bell():
    """Two deep strikes, the second answering the first, then the bell rings out."""
    buf = blank(5.2)
    strike(buf, 0.00, 311.1, BELL, 1.0)        # E♭4
    strike(buf, 1.30, 311.1, BELL, 0.78)
    strike(buf, 1.30, 233.1, BELL, 0.35)       # a lower bell under the answer (B♭3)
    return finish(buf, 0.4)


# A tube's partials (free-free bar: 1, 2.76, 5.40, 8.93), fast highs, a long low
TUBE = [(1.0, 1.0, 1.4), (2.76, 0.55, 0.6), (5.40, 0.28, 0.25), (8.93, 0.12, 0.12)]


def steel_chime():
    """Three tubes falling (G5, E5, C5), then the third again, softly."""
    buf = blank(4.4)
    for at, hz, g in ((0.0, 783.99, 1.0), (0.42, 659.26, 0.9), (0.84, 523.25, 0.95), (2.1, 523.25, 0.45), (2.1, 783.99, 0.3)):
        strike(buf, at, hz, TUBE, g, attack=0.001)
    return finish(buf, 0.3)


def beacon():
    """Three bright beeps and a rest: the plain modern alarm, gentle edges."""
    buf = blank(2.0)
    for k in range(3):
        tone(buf, 0.08 + k * 0.22, 0.13, [(880.0, 0.6), (1760.0, 0.25), (2640.0, 0.1), (3520.0, 0.05)], 1.0, attack=0.006, release=0.025)
    return finish(buf, 0.02)


def soft_rise():
    """A warm chord that swells and settles (C, E, G, D above), slow vibrato; the agent's ramp does the rest."""
    buf = blank(8.0)
    chord = [(261.63, 0.5), (329.63, 0.42), (392.0, 0.38), (587.33, 0.22), (523.25, 0.18)]
    n = len(buf)
    for hz, level in chord:
        w = TAU * hz / RATE
        detune = TAU * (hz * 1.004) / RATE
        for i in range(n):
            t = i / RATE
            swell = math.sin(math.pi * min(1.0, t / 7.6)) ** 1.6
            buf[i] += level * swell * (0.6 * math.sin(w * i + 0.004 * math.sin(TAU * 4.8 * t) * 60) + 0.4 * math.sin(detune * i))
    # A bell-like sparkle on top, twice
    strike(buf, 1.6, 1046.5, [(1.0, 0.18, 0.9), (2.0, 0.06, 0.4), (3.0, 0.03, 0.25)], 1.0)
    strike(buf, 4.4, 1318.5, [(1.0, 0.15, 0.9), (2.0, 0.05, 0.4)], 1.0)
    return finish(buf, 0.3)


# A small alarm-clock bell: bright and inharmonic, short
SMALL = [(1.0, 1.0, 0.09), (1.47, 0.5, 0.07), (2.09, 0.45, 0.05), (2.56, 0.3, 0.04), (3.39, 0.2, 0.03)]


def classic_bell():
    """The wind-up clock: a hammer between two bells, about 16 strikes a second, two bursts."""
    buf = blank(3.6)
    for burst in (0.0, 1.8):
        for k in range(24):
            at = burst + k / 16.0 + random.uniform(-0.002, 0.002)
            hz = 2093.0 if k % 2 == 0 else 2349.3
            strike(buf, at, hz, SMALL, 0.7 + 0.3 * random.random(), attack=0.0005)
    return finish(buf, 0.05)


SOUNDS = {
    "harbour-bell": harbour_bell,
    "steel-chime": steel_chime,
    "beacon": beacon,
    "soft-rise": soft_rise,
    "classic-bell": classic_bell,
}


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    random.seed(6122026)   # the same files every time
    for name, make in SOUNDS.items():
        samples = make()
        pcm = array.array("h", (int(max(-1.0, min(1.0, x)) * 32767) for x in samples))
        with wave.open(os.path.join(out, name + ".wav"), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(pcm.tobytes())
        print(name, round(len(samples) / RATE, 2), "s")


if __name__ == "__main__":
    main()
