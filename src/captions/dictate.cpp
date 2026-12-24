// SPDX-License-Identifier: GPL-3.0-or-later
// Voice typing's listening, in the captions engine (dictate.h).
//
// How the words come:
//   * the sound is cut into 30 ms frames and each is weighed against the
//     room's own noise (which the engine keeps learning), so it knows when
//     someone talks and when they pause;
//   * while they talk, the stretch of talk so far is read again about every
//     second; what two readings in a row agree on is settled ("agree
//     twice"), the rest is shown as still changing;
//   * at a pause of 0.7 s the stretch is read a last time and its words are
//     final: the shell types them. A stretch of 15 s without a pause is cut
//     at its quietest moment in the last 4 s, so nothing waits too long.
// Nothing is written anywhere: the sound and the words live only in memory
// and on the connection.
#include "dictate.h"

#ifndef ZIRAH_DICTATE_WORDS_ONLY
#include "whisper.h"
#endif

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <unistd.h>

namespace zirah::dictate {

namespace {

std::string trim(const std::string &s)
{
    const size_t a = s.find_first_not_of(" \t\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\n");
    return s.substr(a, b - a + 1);
}

#ifndef ZIRAH_DICTATE_WORDS_ONLY
constexpr int kRate = WHISPER_SAMPLE_RATE;   // 16 000
constexpr size_t kFrame = kRate * 30 / 1000;   // 30 ms
constexpr int kBeforeMs = 300;                 // sound kept from before the talk starts
constexpr int kStartMs = 90;                   // talk this long before it counts
constexpr int kPauseMs = 700;                  // a pause this long ends a stretch
constexpr int kLongestMs = 15000;              // a stretch is cut after this long
constexpr int kPromptChars = 160;              // what was said before, as Whisper's lead-in

std::string escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            } else {
                out += char(c);
            }
        }
    }
    return out;
}

struct Inbox {
    std::mutex lock;
    std::condition_variable more;
    std::deque<float> samples;
    bool ended = false;
};

void readSound(Inbox *in)
{
    std::vector<int16_t> buf(4096);
    size_t carry = 0;
    unsigned char odd = 0;
    for (;;) {
        unsigned char *bytes = reinterpret_cast<unsigned char *>(buf.data());
        size_t have = 0;
        if (carry) { bytes[0] = odd; have = 1; carry = 0; }
        const ssize_t n = read(STDIN_FILENO, bytes + have, buf.size() * 2 - have);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        have += size_t(n);
        if (have % 2) { odd = bytes[have - 1]; carry = 1; --have; }
        std::lock_guard<std::mutex> lock(in->lock);
        for (size_t i = 0; i < have / 2; ++i) in->samples.push_back(float(buf[i]) / 32768.0f);
        // Never more than half a minute behind
        const size_t cap = size_t(kRate) * 30;
        while (in->samples.size() > cap) in->samples.pop_front();
        in->more.notify_one();
    }
    std::lock_guard<std::mutex> lock(in->lock);
    in->ended = true;
    in->more.notify_one();
}

float rms(const float *p, size_t n)
{
    if (n == 0) return 0;
    double sum = 0;
    for (size_t i = 0; i < n; ++i) sum += double(p[i]) * p[i];
    return float(std::sqrt(sum / double(n)));
}

// Reads one stretch of sound; "" when there is nothing to read
std::string hear(whisper_context *ctx, std::vector<float> pcm, const std::string &language, const std::string &prompt, int threads,
                 long *tookMs)
{
    // Never a piece under a tenth of a second (CVE-2026-17512, as captions)
    if (pcm.size() < size_t(kRate) / 10) return {};
    // Whisper reads nothing shorter than a second: the rest is quiet
    if (pcm.size() < size_t(kRate) * 105 / 100) pcm.resize(size_t(kRate) * 105 / 100, 0.0f);

    whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    wp.n_threads = threads;
    wp.print_progress = false;
    wp.print_special = false;
    wp.print_realtime = false;
    wp.print_timestamps = false;
    wp.translate = false;
    wp.single_segment = true;
    wp.no_context = true;
    wp.no_timestamps = true;
    wp.max_tokens = 0;
    wp.suppress_nst = true;
    wp.language = language.c_str();
    wp.detect_language = false;
    wp.temperature_inc = 0.0f;
    if (!prompt.empty()) wp.initial_prompt = prompt.c_str();
    // Whisper reads 30 s at a time; a stretch is at most 15 s, so its encoder
    // looks only at the stretch and two seconds more (50 steps a second)
    const int secs = int(pcm.size() / size_t(kRate)) + 3;
    wp.audio_ctx = std::clamp((secs * 50 + 63) / 64 * 64, 512, 1500);

    const auto t0 = std::chrono::steady_clock::now();
    if (whisper_full(ctx, wp, pcm.data(), int(pcm.size())) != 0) return {};
    if (tookMs) *tookMs = long(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    std::string text;
    for (int i = 0; i < whisper_full_n_segments(ctx); ++i) text += whisper_full_get_segment_text(ctx, i);
    return withoutMarks(text);
}
#endif   // ZIRAH_DICTATE_WORDS_ONLY

}   // namespace

std::vector<std::string> words(const std::string &text)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == '\n') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string join(const std::vector<std::string> &w)
{
    std::string out;
    for (const std::string &x : w) {
        if (!out.empty()) out += ' ';
        out += x;
    }
    return out;
}

std::string plain(const std::string &word)
{
    // Marks around a word: ASCII ones and the common others (¿ ¡ « » “ ” „ ‘ ’ … 。 ， ، ؟ ।)
    static const char *const marks[] = {"\xC2\xBF", "\xC2\xA1", "\xC2\xAB", "\xC2\xBB", "\xE2\x80\x9C", "\xE2\x80\x9D", "\xE2\x80\x9E",
                                        "\xE2\x80\x98", "\xE2\x80\x99", "\xE2\x80\xA6", "\xE3\x80\x82", "\xEF\xBC\x8C", "\xD8\x8C", "\xD8\x9F",
                                        "\xE0\xA5\xA4"};
    std::string s = word;
    bool changed = true;
    while (changed && !s.empty()) {
        changed = false;
        // ASCII only: a byte of a letter in UTF-8 is never a mark
        const auto mark = [](char c) { return static_cast<unsigned char>(c) < 0x80 && std::ispunct(static_cast<unsigned char>(c)); };
        if (mark(s.front())) { s.erase(0, 1); changed = true; continue; }
        if (mark(s.back())) { s.pop_back(); changed = true; continue; }
        for (const char *m : marks) {
            const size_t n = strlen(m);
            if (s.size() >= n && s.compare(0, n, m) == 0) { s.erase(0, n); changed = true; break; }
            if (s.size() >= n && s.compare(s.size() - n, n, m) == 0) { s.erase(s.size() - n); changed = true; break; }
        }
    }
    for (char &c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

std::string withoutMarks(const std::string &text)
{
    std::string s = text;
    // [Music], [BLANK_AUDIO], [ Silence ] …: never words
    for (size_t a; (a = s.find('[')) != std::string::npos;) {
        const size_t b = s.find(']', a);
        if (b == std::string::npos) { s.erase(a); break; }
        s.erase(a, b - a + 1);
    }
    // (laughs), (coughing), (Music): a sound in round brackets, up to two words
    for (size_t from = 0, a; (a = s.find('(', from)) != std::string::npos;) {
        const size_t b = s.find(')', a);
        if (b == std::string::npos) break;
        const std::vector<std::string> inside = words(s.substr(a + 1, b - a - 1));
        if (inside.size() <= 2) s.erase(a, b - a + 1);
        else from = b + 1;
    }
    // ♪ and * marks
    for (const char *drop : {"\xE2\x99\xAA", "\xE2\x99\xAB"}) {
        for (size_t at; (at = s.find(drop)) != std::string::npos;) s.erase(at, strlen(drop));
    }
    // Double spaces left behind
    std::string out;
    for (char c : s) {
        if (c == ' ' && !out.empty() && out.back() == ' ') continue;
        out += c;
    }
    return trim(out);
}

bool invented(const std::string &text)
{
    std::string all;
    for (const std::string &w : words(text)) {
        if (!all.empty()) all += ' ';
        all += plain(w);
    }
    static const char *const known[] = {
        "you", "thank you", "thank you very much", "thanks", "thanks for watching", "thank you for watching", "thanks for watching!",
        "bye", "bye bye", "please subscribe", "subtitles by the amara.org community", "subscribe to the channel",
        "untertitel der amara.org-community", "untertitel im auftrag des zdf", "vielen dank", "sous-titres réalisés par la communauté d'amara.org",
        "merci", "merci d'avoir regardé", "gracias", "gracias por ver", "grazie", "obrigado", "dank je", "dziękuję", "děkuji",
        "продолжение следует", "شكرا", "شكرا لكم",
    };
    for (const char *k : known) {
        if (all == k) return true;
    }
    return false;
}

std::vector<std::string> Agreement::add(const std::vector<std::string> &reading)
{
    const auto same = [](const std::string &a, const std::string &b) { return plain(a) == plain(b); };
    // The new reading starts with the settled words: the words it and the
    // reading before both give after them are settled too
    const bool follows = reading.size() >= fixed.size() && std::equal(fixed.begin(), fixed.end(), reading.begin(), same);
    if (follows) {
        size_t k = fixed.size();
        while (k < reading.size() && k < last.size() && same(reading[k], last[k])) ++k;
        for (size_t i = fixed.size(); i < k; ++i) fixed.push_back(reading[i]);
    }
    last = reading;
    std::vector<std::string> shown = fixed;
    if (reading.size() > fixed.size()) shown.insert(shown.end(), reading.begin() + long(fixed.size()), reading.end());
    return shown;
}

#ifndef ZIRAH_DICTATE_WORDS_ONLY
int run(whisper_context *ctx, const std::string &language, Say say)
{
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    // Voice typing has the person's attention: all but one core, up to 8
    const int threads = int(std::min(8u, cores > 2 ? cores - 1 : cores));

    Inbox in;
    std::thread reader(readSound, &in);
    reader.detach();

    float floor = 0.003f;          // the room's noise
    bool talking = false;
    int talkRun = 0;               // talk frames in a row, before a stretch starts
    int quietMs = 0;               // quiet since the last talk, in a stretch
    int talkMs = 0;                // talk heard in this stretch
    std::deque<float> before;      // the last moment before talk
    std::vector<float> stretch;    // the stretch of talk so far
    size_t readUpTo = 0;           // how much of it the last reading had
    std::string said;              // what was said before (Whisper's lead-in)
    std::string shownLast;
    Agreement agree;
    int stepMs = 900;
    auto lastRead = std::chrono::steady_clock::now();

    const auto lead = [&] { return said.size() > size_t(kPromptChars) ? said.substr(said.size() - kPromptChars) : said; };
    const auto finish = [&](std::vector<float> part, bool over) -> bool {
        std::string text = hear(ctx, std::move(part), language, lead(), threads, nullptr);
        // A moment of sound that reads as one of Whisper's inventions: nobody said it
        if (!text.empty() && invented(text) && talkMs < 1500) text.clear();
        // Nothing heard this time, but two readings agreed on words: those were said
        if (text.empty() && !agree.fixed.empty()) text = join(agree.fixed);
        agree.clear();
        shownLast.clear();
        readUpTo = 0;
        if (!text.empty()) {
            if (!say("{\"final\":\"" + escape(text) + "\"}")) return false;
            said = trim(said + " " + text);
        }
        if (over && !say("{\"talking\":false}")) return false;
        return true;
    };

    for (;;) {
        std::vector<float> fresh;
        bool ended;
        {
            std::unique_lock<std::mutex> lock(in.lock);
            in.more.wait_for(lock, std::chrono::milliseconds(100), [&] { return in.ended || in.samples.size() >= kFrame; });
            const size_t whole = in.samples.size() / kFrame * kFrame;
            fresh.assign(in.samples.begin(), in.samples.begin() + long(whole));
            in.samples.erase(in.samples.begin(), in.samples.begin() + long(whole));
            ended = in.ended;
        }

        for (size_t at = 0; at + kFrame <= fresh.size(); at += kFrame) {
            const float *f = fresh.data() + at;
            const float level = rms(f, kFrame);
            // The room's noise: follows quiet down quickly, sound up slowly
            if (level < floor) floor = 0.8f * floor + 0.2f * level;
            else floor += (level - floor) * 0.002f;
            floor = std::clamp(floor, 0.0005f, 0.05f);
            const bool voice = level > std::max(0.008f, floor * 2.5f);

            if (!talking) {
                before.insert(before.end(), f, f + kFrame);
                while (before.size() > size_t(kRate) * kBeforeMs / 1000) before.pop_front();
                talkRun = voice ? talkRun + 30 : 0;
                if (talkRun >= kStartMs) {
                    talking = true;
                    stretch.assign(before.begin(), before.end());
                    before.clear();
                    talkMs = talkRun;
                    quietMs = 0;
                    readUpTo = 0;
                    lastRead = std::chrono::steady_clock::now();
                    if (!say("{\"talking\":true}")) return 0;
                }
                continue;
            }

            stretch.insert(stretch.end(), f, f + kFrame);
            if (voice) { quietMs = 0; talkMs += 30; }
            else quietMs += 30;

            if (quietMs >= kPauseMs) {
                talking = false;
                talkRun = 0;
                if (!finish(std::move(stretch), true)) return 0;
                stretch.clear();
                continue;
            }
            if (stretch.size() >= size_t(kRate) * kLongestMs / 1000) {
                // Cut at the quietest fifth of a second in the last 4 s
                const size_t win = size_t(kRate) / 5;
                const size_t from = stretch.size() - size_t(kRate) * 4;
                size_t cut = stretch.size() - win / 2;
                float least = 1e9f;
                for (size_t s = from; s + win <= stretch.size(); s += kFrame) {
                    const float l = rms(stretch.data() + s, win);
                    if (l < least) { least = l; cut = s + win / 2; }
                }
                std::vector<float> head(stretch.begin(), stretch.begin() + long(cut));
                stretch.erase(stretch.begin(), stretch.begin() + long(cut));
                const int keptTalk = talkMs;
                if (!finish(std::move(head), false)) return 0;
                talkMs = std::max(0, keptTalk - int(cut * 1000 / size_t(kRate)));
            }
        }

        // A reading while they talk: about every second, longer when the
        // computer needs longer, and only when there is new sound
        const auto now = std::chrono::steady_clock::now();
        if (talking && stretch.size() > readUpTo + kFrame * 10 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - lastRead).count() >= stepMs) {
            long took = 0;
            readUpTo = stretch.size();
            const std::string text = hear(ctx, stretch, language, lead(), threads, &took);
            lastRead = std::chrono::steady_clock::now();
            stepMs = std::clamp(int(took * 1.25), 700, 4000);
            const std::vector<std::string> shown = agree.add(words(text));
            const std::string line = join(shown);
            if (line != shownLast) {
                shownLast = line;
                if (!say("{\"live\":\"" + escape(line) + "\",\"fixed\":" + std::to_string(agree.fixed.size()) + "}")) return 0;
            }
        }

        if (ended) {
            bool empty;
            {
                std::lock_guard<std::mutex> lock(in.lock);
                empty = in.samples.size() < kFrame;
            }
            if (!empty) continue;
            if (talking && !finish(std::move(stretch), true)) return 0;
            say("{\"done\":true}");
            return 0;
        }
    }
}

#endif   // ZIRAH_DICTATE_WORDS_ONLY

}   // namespace zirah::dictate
