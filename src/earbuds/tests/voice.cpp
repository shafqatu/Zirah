// SPDX-License-Identifier: MIT
// Copyright (c) 2026 the Zirah project. MIT, not Zirah's GPL, so it may load
// Fraunhofer's libfdk-aac (the "aac" add-on): src/earbuds/mic/LICENSE.mit
// The microphone's sound: the AirPods' format (made with Apple's own encoder,
// data/tone.eld, one second of 440 Hz) taken apart, and the buffer between
// Bluetooth's bursts and an app's pace, with clocks that don't agree.
#include "voice.h"

#include <cstdio>
#include <cstdlib>
#include <random>

using namespace earbuds;
static int failed = 0, passed = 0;
#define CHECK(x) do { if (x) ++passed; else { ++failed; std::printf("FAIL line %d  %s\n", __LINE__, #x); } } while (0)

// How strong @f is in @s (Goertzel), 1 = a full sine
static double tone(const std::vector<float> &s, size_t from, size_t n, double f)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i) { const double a = 2 * M_PI * f * double(i) / kVoiceRate; re += s[from + i] * std::cos(a); im += s[from + i] * std::sin(a); }
    return 2 * std::sqrt(re * re + im * im) / double(n);
}

int main(int argc, char **argv)
{
    FILE *f = std::fopen(argc > 1 ? argv[1] : ZIRAH_TONE, "rb");
    if (!f) { std::puts("no tone.eld"); return 1; }
    std::vector<uint8_t> b(1 << 16);
    b.resize(std::fread(b.data(), 1, b.size(), f));
    std::fclose(f);
    Voice voice;
    // Fraunhofer's library comes with the "aac" add-on, so a build machine may not have it
    // (LD_LIBRARY_PATH=a folder with libfdk-aac.so.2 tests it all)
    if (!voice.ok() && !getenv("ZIRAH_NEED_AAC")) { std::puts("SKIPPED: no libfdk-aac.so.2 (the aac add-on); set LD_LIBRARY_PATH to test the AirPods' microphone"); return 0; }
    CHECK(voice.ok());
    std::vector<float> out;
    int pieces = 0;
    for (size_t at = 0; at + 2 <= b.size(); ++pieces) { const int len = b[at] | b[at + 1] << 8; voice.piece(b.data() + at + 2, len, out); at += 2 + size_t(len); }
    CHECK(pieces == 134 && out.size() == 134u * 480);
    const double at440 = tone(out, 16000, 32000, 440);
    std::printf("440 Hz: %.3f of 0.4; 330 Hz: %.4f; 880 Hz: %.4f\n", at440, tone(out, 16000, 32000, 330), tone(out, 16000, 32000, 880));
    CHECK(at440 > 0.36 && at440 < 0.44);                         // 0.1, four times louder
    CHECK(tone(out, 16000, 32000, 330) < 0.005 && tone(out, 16000, 32000, 880) < 0.005);
    // Garbage: no crash, the time stays right, nothing above full
    std::mt19937 r(7);
    out.clear();
    for (int i = 0; i < 4000; ++i) { std::vector<uint8_t> g(1 + r() % 300); for (auto &x : g) x = uint8_t(r()); const size_t was = out.size(); voice.piece(g.data(), int(g.size()), out); if (out.size() == was) ++failed; if (out.size() > 1u << 20) out.clear(); }
    float top = 0;
    for (float v : out) { if (!std::isfinite(v)) ++failed; top = std::max(top, std::fabs(v)); }
    CHECK(top <= 1.0f);

    // Two minutes: sound in bursts of four pieces, 0.02 % faster than the app takes it
    static Ring ring;
    std::vector<float> got;
    double phase = 0, owed = 0;
    int silent = 0;
    for (int ms = 0; ms < 120000; ms += 16) {
        owed += 64.0 * 16 * 1.0002;
        while (owed >= 1920) { std::vector<float> in(1920); for (float &v : in) { v = float(0.5 * std::sin(phase)); phase += 2 * M_PI * 440 / kVoiceRate; } ring.write(in); owed -= 1920; }
        float o[1024];
        ring.read(o, 1024);
        if (ms > 1000) { for (float v : o) { got.push_back(v); if (v == 0.0f) ++silent; } }
    }
    CHECK(silent < 3);                                          // (a sine does pass zero)
    float jump = 0;
    for (size_t i = 1; i < got.size(); ++i) jump = std::max(jump, std::fabs(got[i] - got[i - 1]));
    CHECK(jump < 0.024f);                                       // 0.0216 is the sine itself: never a click
    CHECK(ring.waiting() > 2000 && ring.waiting() < 12000);
    // Too little: silence, then ready again, not scraps
    std::vector<float> few(480, 0.3f);
    ring.clear();
    float o[1024];
    ring.read(o, 1024);
    ring.write(few);
    ring.read(o, 1024);
    CHECK(o[0] == 0 && o[1023] == 0 && ring.waiting() == 480);
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
