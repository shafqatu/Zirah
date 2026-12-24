// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-read-engine: read aloud's speech engine (docs/design.md, "Read
// aloud"). One runs for each player that connects to /run/zirah-read.sock
// (zirah-read-engine.socket, Accept=yes), inside the walls of live captions'
// engine (zirah-read-engine@.service): a throwaway user, no network, no home
// folders, the voices read only. It turns text from anywhere (a web page, a
// mail) into sound, so it is treated as the part most likely to be taken over.
//
// The connection is this program's standard input and output:
//   in:  one line of JSON, {"voice":"en_GB-cori-high"} (a natural voice of
//        voices.json, from /var/lib/zirah-read) or {"voice":"espeak:en-gb"}
//        (eSpeak NG's own); then a line for each sentence to say,
//        {"say":"…","speed":1.25};
//   out: {"ready":true,"rate":22050} once the voice is loaded (or
//        {"error":"…"}); then for each sentence, in order, a line
//        {"samples":N,"marks":[[at,sample],…]} and N samples of sound
//        (16-bit little-endian, one channel). A mark is where a word starts:
//        "at" is its place in the sentence (in characters) when the engine
//        knows it (eSpeak NG), -1 when it only knows it's the next word (a
//        natural voice's timing of its sounds, or for a voice that doesn't time
//        them, its share of the phonemes); none when it can't tell.
// Nothing is written anywhere: the text and the sound live only in memory
// and on the connection.
#include "piper.h"
#include <espeak-ng/speak_lib.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

const char *kVoices = "/var/lib/zirah-read";
const char *kList = "/usr/share/zirah/read/voices.json";
constexpr size_t kMaxLine = 8192;       // one sentence (the shell cuts longer ones)

std::string escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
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

bool writeAll(const void *data, size_t size)
{
    const char *p = static_cast<const char *>(data);
    while (size > 0) {
        const ssize_t n = write(STDOUT_FILENO, p, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        p += n;
        size -= size_t(n);
    }
    return true;
}

bool say(const std::string &json)
{
    const std::string line = json + "\n";
    return writeAll(line.data(), line.size());
}

void fail(const std::string &why)
{
    say("{\"error\":\"" + escape(why) + "\"}");
    fprintf(stderr, "zirah-read-engine: %s\n", why.c_str());
}

// A line from the player; false at its end
bool readLine(std::string &line)
{
    line.clear();
    for (;;) {
        char c;
        const ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        if (c == '\n') return true;
        if (line.size() >= kMaxLine) {
            // Too long: skipped to its end
            while (read(STDIN_FILENO, &c, 1) == 1 && c != '\n') {}
            line.clear();
            return true;
        }
        line += c;
    }
}

// A string field of a line ({"say":"…"}), with JSON's escapes undone
std::string field(const std::string &line, const char *name)
{
    const std::string key = std::string("\"") + name + "\"";
    size_t at = line.find(key);
    if (at == std::string::npos) return {};
    at = line.find(':', at + key.size());
    if (at == std::string::npos) return {};
    at = line.find('"', at);
    if (at == std::string::npos) return {};
    std::string out;
    for (size_t i = at + 1; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') return out;
        if (c != '\\' || i + 1 >= line.size()) { out += c; continue; }
        const char e = line[++i];
        switch (e) {
        case 'n': out += ' '; break;
        case 't': out += ' '; break;
        case 'r': break;
        case 'u': {
            if (i + 4 >= line.size()) return out;
            unsigned cp = unsigned(strtoul(line.substr(i + 1, 4).c_str(), nullptr, 16));
            i += 4;
            // A surrogate pair
            if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < line.size() && line[i + 1] == '\\' && line[i + 2] == 'u') {
                const unsigned lo = unsigned(strtoul(line.substr(i + 3, 4).c_str(), nullptr, 16));
                if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
            }
            if (cp < 0x20 || (cp >= 0xD800 && cp < 0xE000)) { out += ' '; break; }
            if (cp < 0x80) out += char(cp);
            else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
            else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
            break;
        }
        default: out += e;
        }
    }
    return out;
}

double number(const std::string &line, const char *name, double fallback)
{
    const std::string key = std::string("\"") + name + "\"";
    size_t at = line.find(key);
    if (at == std::string::npos) return fallback;
    at = line.find(':', at + key.size());
    if (at == std::string::npos) return fallback;
    char *end = nullptr;
    const double v = strtod(line.c_str() + at + 1, &end);
    return end == line.c_str() + at + 1 || !std::isfinite(v) ? fallback : v;
}

bool plainName(const std::string &s, size_t max)
{
    if (s.empty() || s.size() > max) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}

// Text as eSpeak NG and the voices take it: valid UTF-8 without control
// characters (anything else becomes a space)
std::string clean(const std::string &in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        const unsigned char c = in[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool ok = n > 0 && i + n <= in.size();
        for (size_t k = 1; ok && k < n; ++k) ok = (static_cast<unsigned char>(in[i + k]) >> 6) == 2;
        if (!ok) { out += ' '; ++i; continue; }
        if (n == 1 && (c < 0x20 || c == 0x7F)) out += ' ';
        else out.append(in, i, n);
        i += n;
    }
    return out;
}

std::string readFile(const char *path)
{
    std::string out;
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return out;
    char buf[8192];
    for (ssize_t n; (n = read(fd, buf, sizeof buf)) > 0;) out.append(buf, size_t(n));
    close(fd);
    return out;
}

}   // namespace

// The folder and the voice's two files as the fetcher left them: plain files
// (no links) owned by zirah-read or root, writable by nobody else and not by
// this engine's throwaway user, their sizes the ones in /usr's list; nothing
// can be made in the folder. "" when all holds.
std::string wallsHold(const std::string &id, std::string &model, std::string &config)
{
    model = std::string(kVoices) + "/" + id + ".onnx";
    config = model + ".json";
    struct stat dir, m, c;
    if (lstat(kVoices, &dir) != 0 || !S_ISDIR(dir.st_mode)) return "The voices' folder isn't a folder";
    if (lstat(model.c_str(), &m) != 0 || !S_ISREG(m.st_mode) || lstat(config.c_str(), &c) != 0 || !S_ISREG(c.st_mode))
        return "The voice isn't here (or isn't a plain file)";
    const uid_t me = geteuid();
    for (const struct stat *x : {&dir, &m, &c}) {
        if (x->st_uid == me) return "The voices belong to the engine itself";
        if ((x->st_mode & (S_IWGRP | S_IWOTH)) != 0) return "Others may change the voices";
    }
    if (access(model.c_str(), W_OK) == 0 || access(config.c_str(), W_OK) == 0 || access(kVoices, W_OK) == 0)
        return "The voices could be changed from inside the engine's walls";
    const std::string probe = std::string(kVoices) + "/.zirah-read-wallcheck";
    const int fd = open(probe.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd >= 0) {
        close(fd);
        unlink(probe.c_str());
        return "The voices could be changed from inside the engine's walls";
    }
    // The sizes Zirah's list gives them (the fetcher checked their
    // fingerprints against the same list before putting them here)
    const std::string list = readFile(kList);
    if (list.empty()) return "Zirah's list of voices can't be read";
    const size_t at = list.find("\"id\": \"" + id + "\"");
    if (at == std::string::npos) return "Unknown voice";
    const size_t end = list.find('}', at);
    const std::string entry = list.substr(at, end == std::string::npos ? std::string::npos : end - at);
    const size_t b = entry.find("\"bytes\":"), cb = entry.find("\"configBytes\":");
    if (b == std::string::npos || cb == std::string::npos) return "Zirah's list of voices is damaged";
    if ((long long)m.st_size != atoll(entry.c_str() + b + 8) || (long long)c.st_size != atoll(entry.c_str() + cb + 14))
        return "The voice isn't the size Zirah's list says";
    return {};
}

namespace {

// ---- eSpeak NG's own voices: the sound and where each word starts
struct Heard {
    std::vector<int16_t> samples;
    std::vector<std::pair<int, long>> marks;   // (character, sample)
    int rate = 22050;
};
Heard *g_heard = nullptr;

int espeakSound(short *wav, int count, espeak_EVENT *events)
{
    if (!g_heard) return 1;
    if (wav && count > 0) g_heard->samples.insert(g_heard->samples.end(), wav, wav + count);
    for (espeak_EVENT *e = events; e && e->type != espeakEVENT_LIST_TERMINATED; ++e)
        if (e->type == espeakEVENT_WORD)
            g_heard->marks.emplace_back(std::max(0, e->text_position - 1), long(e->audio_position) * g_heard->rate / 1000);
    return 0;
}

int sayEspeak(const std::string &voice, int rate)
{
    if (espeak_SetVoiceByName(voice.c_str()) != EE_OK) { fail("eSpeak NG has no voice " + voice + "."); return 1; }
    if (!say("{\"ready\":true,\"rate\":" + std::to_string(rate) + "}")) return 0;
    espeak_SetSynthCallback(espeakSound);
    std::string line;
    while (readLine(line)) {
        const std::string text = clean(field(line, "say"));
        const double speed = std::clamp(number(line, "speed", 1.0), 0.5, 3.0);
        Heard heard;
        heard.rate = rate;
        g_heard = &heard;
        espeak_SetParameter(espeakRATE, int(std::lround(175 * speed)), 0);
        if (!text.empty()) espeak_Synth(text.c_str(), text.size() + 1, 0, POS_CHARACTER, 0, espeakCHARS_UTF8, nullptr, nullptr);
        espeak_Synchronize();
        g_heard = nullptr;
        std::string marks;
        for (const auto &[at, sample] : heard.marks)
            marks += (marks.empty() ? "" : ",") + std::string("[") + std::to_string(at) + "," + std::to_string(sample) + "]";
        if (!say("{\"samples\":" + std::to_string(heard.samples.size()) + ",\"marks\":[" + marks + "]}")) return 0;
        if (!heard.samples.empty() && !writeAll(heard.samples.data(), heard.samples.size() * sizeof(int16_t))) return 0;
    }
    return 0;
}

// ---- a natural voice (Piper): the sound, and from its sounds' timing where
// each word starts (after each space among its phonemes)
int sayPiper(piper_synthesizer *synth, int rate)
{
    piper_audio_chunk chunk;
    const piper_synthesize_options defaults = piper_default_synthesize_options(synth);
    if (!say("{\"ready\":true,\"rate\":" + std::to_string(rate) + "}")) return 0;
    std::string line;
    while (readLine(line)) {
        const std::string text = clean(field(line, "say"));
        const double speed = std::clamp(number(line, "speed", 1.0), 0.5, 3.0);
        piper_synthesize_options opts = defaults;
        opts.length_scale = float(defaults.length_scale / speed);
        std::vector<int16_t> samples;
        std::vector<long> marks;
        if (!text.empty() && piper_synthesize_start(synth, text.c_str(), &opts) == PIPER_OK) {
            int status;
            do {
                status = piper_synthesize_next(synth, &chunk);
                if (status < 0) break;
                const long base = long(samples.size());
                // Where words start: the first sound after the start or after a space
                if (chunk.alignments && chunk.num_alignments > 0 && chunk.phonemes) {
                    long at = base;
                    size_t id = 0;
                    bool wordNext = true;
                    for (size_t p = 0; p < chunk.num_phonemes && id < chunk.num_alignments;) {
                        const char32_t cp = chunk.phonemes[p];
                        size_t n = 0;
                        while (p < chunk.num_phonemes && chunk.phonemes[p] != 0) { ++n; ++p; }
                        ++p;   // the 0 between groups
                        if (n == 0) continue;
                        if (cp == U' ') wordNext = true;
                        else if (cp != U'^' && cp != U'$' && cp != U'_' && wordNext) { marks.push_back(at); wordNext = false; }
                        for (size_t k = 0; k < n && id < chunk.num_alignments; ++k) at += std::max(0, chunk.alignments[id++]);
                    }
                } else if (chunk.phonemes && chunk.num_phonemes > 0 && chunk.num_samples > 0) {
                    // A voice that doesn't time its sounds (most of piper-voices'):
                    // each phoneme taken as equally long, so a word starts where
                    // its share of the phonemes says
                    size_t total = 0;
                    for (size_t p = 0; p < chunk.num_phonemes; ++p) if (chunk.phonemes[p] != 0) ++total;
                    size_t before = 0;
                    bool wordNext = true;
                    for (size_t p = 0; p < chunk.num_phonemes && total > 0;) {
                        const char32_t cp = chunk.phonemes[p];
                        size_t n = 0;
                        while (p < chunk.num_phonemes && chunk.phonemes[p] != 0) { ++n; ++p; }
                        ++p;
                        if (n == 0) continue;
                        if (cp == U' ') wordNext = true;
                        else if (cp != U'^' && cp != U'$' && cp != U'_' && wordNext) {
                            marks.push_back(base + long(double(before) / double(total) * double(chunk.num_samples)));
                            wordNext = false;
                        }
                        before += n;
                    }
                }
                for (size_t i = 0; i < chunk.num_samples; ++i)
                    samples.push_back(int16_t(std::lround(std::clamp(chunk.samples[i], -1.0f, 1.0f) * 32767.0f)));
            } while (status != PIPER_DONE);
        }
        std::string m;
        for (const long s : marks) m += (m.empty() ? "" : ",") + std::string("[-1,") + std::to_string(s) + "]";
        if (!say("{\"samples\":" + std::to_string(samples.size()) + ",\"marks\":[" + m + "]}")) return 0;
        if (!samples.empty() && !writeAll(samples.data(), samples.size() * sizeof(int16_t))) return 0;
    }
    return 0;
}

}   // namespace

int main()
{
    signal(SIGPIPE, SIG_IGN);

    // The first line: which voice
    std::string first;
    if (!readLine(first)) return 0;
    const std::string voice = field(first, "voice");

    if (voice.rfind("espeak:", 0) == 0) {
        const std::string name = voice.substr(7);
        if (!plainName(name, 16)) { fail("Unknown voice."); return 1; }
        const int rate = espeak_Initialize(AUDIO_OUTPUT_SYNCHRONOUS, 4096, nullptr, espeakINITIALIZE_DONT_EXIT);
        if (rate <= 0) { fail("eSpeak NG didn't start."); return 1; }
        const int code = sayEspeak(name, rate);
        espeak_Terminate();
        return code;
    }

    if (!plainName(voice, 48)) { fail("Unknown voice."); return 1; }
    // Its own part of the walls (zirah-ai-wallcheck checks the rest before it
    // starts): the voice must be what the fetcher checked and put there, and
    // nothing in here may change it
    std::string model, config;
    if (const std::string why = wallsHold(voice, model, config); !why.empty()) { fail(why + "."); return 1; }
    // Its sound's rate, from its settings (22 050 for every voice Zirah lists)
    const std::string settings = readFile(config.c_str());
    const size_t r = settings.find("\"sample_rate\":");
    const int rate = r == std::string::npos ? 22050 : std::clamp(atoi(settings.c_str() + r + 14), 8000, 48000);
    piper_synthesizer *synth = piper_create(model.c_str(), config.c_str(), nullptr);
    if (!synth) { fail("The voice couldn't be loaded."); return 1; }
    const int code = sayPiper(synth, rate);
    piper_free(synth);
    return code;
}
