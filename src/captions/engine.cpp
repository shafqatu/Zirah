// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-captions-engine: live captions' speech engine (docs/design.md,
// "Live captions"). One runs for each listener that connects to
// /run/zirah-captions.sock (zirah-captions-engine.socket, Accept=yes), inside the
// same walls as the AI engine (zirah-captions-engine@.service): a throwaway
// user, no network, no home folders, the models read only.
//
// The connection is this program's standard input and output:
//   in:  one line of JSON, {"model":"base.en","language":"en"}, then the
//        sound as 16-bit little-endian samples, one channel, 16 000 a second;
//   out: lines of JSON: {"ready":true,...} once the model is loaded, then
//        {"text":"…","final":false} as words come and {"final":true,...}
//        when a sentence is done; {"error":"…"} before giving up.
// Nothing is written anywhere: the sound and the words live only in memory
// and on the connection.
//
// How the words come (whisper.cpp's own "stream" example, without its SDL):
// every step (2 s, longer on a slow computer) the newest sound joins what
// came before it and the whole window (up to 10 s) is read again, so the
// line being spoken firms up as it goes; after a full window, or when
// someone stops talking, the line is final and the next one starts with the
// last 0.2 s of sound.
#include "whisper.h"
#include "ggml-backend.h"
#include "dictate.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

const char *kModels = "/var/lib/zirah-captions";
const char *kList = "/usr/share/zirah/captions/models.json";
constexpr int kRate = WHISPER_SAMPLE_RATE;   // 16 000
constexpr int kKeepMs = 200;
constexpr int kLengthMs = 10000;

std::mutex g_writeLock;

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

// One line to the listener; false once it has gone
bool say(const std::string &json)
{
    std::lock_guard<std::mutex> lock(g_writeLock);
    std::string line = json + "\n";
    const char *p = line.data();
    size_t left = line.size();
    while (left > 0) {
        const ssize_t n = write(STDOUT_FILENO, p, left);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        p += n;
        left -= size_t(n);
    }
    return true;
}

void fail(const std::string &why)
{
    say("{\"error\":\"" + escape(why) + "\"}");
    fprintf(stderr, "zirah-captions-engine: %s\n", why.c_str());
}

// A string field of the first line ({"model":"base.en", …}); only plain values
std::string field(const std::string &line, const char *name)
{
    const std::string key = std::string("\"") + name + "\"";
    size_t at = line.find(key);
    if (at == std::string::npos) return {};
    at = line.find(':', at + key.size());
    if (at == std::string::npos) return {};
    at = line.find('"', at);
    if (at == std::string::npos) return {};
    const size_t end = line.find('"', at + 1);
    if (end == std::string::npos) return {};
    return line.substr(at + 1, end - at - 1);
}

bool plainName(const std::string &s, size_t max)
{
    if (s.empty() || s.size() > max) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'; });
}

// The sound so far, filled by the reading thread
struct Inbox {
    std::mutex lock;
    std::condition_variable more;
    std::deque<float> samples;
    bool ended = false;
};

void readSound(Inbox *in)
{
    std::vector<int16_t> buf(4096);
    size_t carry = 0;   // an odd byte left over from the last read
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
        // Never more than a minute behind: older sound is dropped (a slow
        // computer shows what is said now, not what was said long ago)
        const size_t cap = size_t(kRate) * 60;
        while (in->samples.size() > cap) in->samples.pop_front();
        in->more.notify_one();
    }
    std::lock_guard<std::mutex> lock(in->lock);
    in->ended = true;
    in->more.notify_one();
}

float loudness(const std::vector<float> &pcm, size_t from)
{
    if (from >= pcm.size()) return 0;
    double sum = 0;
    for (size_t i = from; i < pcm.size(); ++i) sum += double(pcm[i]) * pcm[i];
    return float(std::sqrt(sum / double(pcm.size() - from)));
}

// Whisper's non-speech marks that aren't worth showing; sounds such as
// "[Music]" or "(laughs)" stay, they say what is heard
std::string tidy(std::string s)
{
    for (const char *drop : {"[BLANK_AUDIO]", "[ Silence ]", "[silence]", "(silence)"}) {
        size_t at;
        while ((at = s.find(drop)) != std::string::npos) s.erase(at, strlen(drop));
    }
    const size_t a = s.find_first_not_of(" \t\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\n");
    return s.substr(a, b - a + 1);
}

}   // namespace

// The folder and the model as the fetcher left them: a folder and a plain
// file (no links) owned by zirah-captions or root, writable by nobody else
// and not by this engine's throwaway user, the model's size the one in
// /usr's list; a file can't be made in the folder. "" when all holds.
std::string wallsHold(const std::string &path, const std::string &model)
{
    struct stat dir, file;
    if (lstat(kModels, &dir) != 0 || !S_ISDIR(dir.st_mode)) return "The speech models' folder isn't a folder";
    if (lstat(path.c_str(), &file) != 0 || !S_ISREG(file.st_mode)) return "The speech model isn't a plain file";
    const uid_t me = geteuid();
    for (const struct stat *x : {&dir, &file}) {
        if (x->st_uid == me) return "The speech models belong to the engine itself";
        if ((x->st_mode & (S_IWGRP | S_IWOTH)) != 0) return "Others may change the speech models";
    }
    if (dir.st_uid != file.st_uid && file.st_uid != 0) return "The speech model has another owner than its folder";
    if (access(path.c_str(), W_OK) == 0 || access(kModels, W_OK) == 0) return "The speech models could be changed from inside the engine's walls";
    const std::string probe = std::string(kModels) + "/.zirah-captions-wallcheck";
    const int fd = open(probe.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd >= 0) {
        close(fd);
        unlink(probe.c_str());
        return "The speech models could be changed from inside the engine's walls";
    }
    // The size Zirah's list gives it (the fetcher checked the SHA-256 against
    // the same list before putting it here)
    const int lf = open(kList, O_RDONLY | O_CLOEXEC);
    if (lf < 0) return "Zirah's list of speech models can't be read";
    std::string list;
    char buf[4096];
    for (ssize_t n; (n = read(lf, buf, sizeof buf)) > 0;) list.append(buf, size_t(n));
    close(lf);
    const size_t at = list.find("\"id\": \"" + model + "\"");
    if (at == std::string::npos) return "Unknown speech model";
    const size_t end = list.find('}', at);
    const std::string entry = list.substr(at, end == std::string::npos ? std::string::npos : end - at);
    size_t b = entry.find("\"bytes\":");
    if (b == std::string::npos) return "Zirah's list of speech models is damaged";
    const long long listed = atoll(entry.c_str() + b + 8);
    if (listed <= 0 || (long long)file.st_size != listed) return "The speech model isn't the size Zirah's list says";
    // Memory: used only when it needs at most half the computer's and 1 GB, as the AI's models
    b = entry.find("\"needGB\":");
    const double need = b == std::string::npos ? 0.5 : atof(entry.c_str() + b + 9);
    long long totalKb = 0;
    if (FILE *mf = fopen("/proc/meminfo", "re")) {
        char line[256];
        while (fgets(line, sizeof line, mf)) if (sscanf(line, "MemTotal: %lld kB", &totalKb) == 1) break;
        fclose(mf);
    }
    if (totalKb > 0 && need > double(totalKb) / 1048576.0 / 2 + 1) return "This computer hasn't the memory for that speech model";
    return {};
}

int main()
{
    signal(SIGPIPE, SIG_IGN);

    // The first line: which model, which language
    std::string first;
    for (;;) {
        char c;
        const ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        if (c == '\n') break;
        first += c;
        if (first.size() > 1024) { fail("The first line is too long."); return 1; }
    }
    const std::string model = field(first, "model");
    std::string language = field(first, "language");
    if (!plainName(model, 24)) { fail("Unknown speech model."); return 1; }
    if (!plainName(language, 8)) language = "auto";
    const bool english = model.size() > 3 && model.compare(model.size() - 3, 3, ".en") == 0;
    if (english) language = "en";

    // Its own part of the walls. zirah-ai-wallcheck checks the rest before
    // it starts, but its models test is the AI's folder, not this one: here
    // the speech models must be what the fetcher checked and put there, and
    // nothing in here may change them (wallsHold()).
    const std::string path = std::string(kModels) + "/ggml-" + model + ".bin";
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) { fail("The speech model isn't downloaded yet."); return 1; }
    {
        const std::string why = wallsHold(path, model);
        if (!why.empty()) { fail(why + "; not starting."); return 1; }
    }

    whisper_log_set([](enum ggml_log_level, const char *, void *) {}, nullptr);
    // Debian's ggml finds its processor parts (the best for this chip) at run time
    ggml_backend_load_all();
    whisper_context_params cparams = whisper_context_default_params();
    cparams.use_gpu = false;
    cparams.flash_attn = false;
    const auto t0 = std::chrono::steady_clock::now();
    whisper_context *ctx = whisper_init_from_file_with_params(path.c_str(), cparams);
    if (!ctx) { fail("The speech model couldn't be read."); return 1; }
    const long loadMs = long(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());

    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    const int threads = int(std::min(4u, std::max(1u, cores > 2 ? cores - 1 : cores)));
    if (!say("{\"ready\":true,\"model\":\"" + escape(model) + "\",\"language\":\"" + escape(language) + "\",\"threads\":" +
             std::to_string(threads) + ",\"loadMs\":" + std::to_string(loadMs) + "}")) {
        whisper_free(ctx);
        return 0;
    }
    // Voice typing listens its own way (dictate.cpp)
    if (field(first, "mode") == "dictate") {
        const int code = zirah::dictate::run(ctx, language, say);
        whisper_free(ctx);
        return code;
    }

    Inbox in;
    std::thread reader(readSound, &in);
    reader.detach();

    int stepMs = 2000;
    std::vector<float> window;   // the line being heard: kept sound + new sound
    std::string partial;         // what was said in it so far
    bool live = true;
    while (live) {
        std::vector<float> fresh;
        {
            std::unique_lock<std::mutex> lock(in.lock);
            const size_t want = size_t(kRate) * stepMs / 1000;
            in.more.wait(lock, [&] { return in.ended || in.samples.size() >= want; });
            if (in.ended && in.samples.empty()) break;
            // Behind (the computer is slower than speech): keep only the
            // newest window's worth
            const size_t most = size_t(kRate) * kLengthMs / 1000;
            while (in.samples.size() > most) in.samples.pop_front();
            fresh.assign(in.samples.begin(), in.samples.end());
            in.samples.clear();
            if (in.ended) live = false;
        }

        const bool quiet = loudness(fresh, 0) < 0.004f;
        window.insert(window.end(), fresh.begin(), fresh.end());
        const size_t cap = size_t(kRate) * (kLengthMs + kKeepMs) / 1000;
        if (window.size() > cap) window.erase(window.begin(), window.begin() + long(window.size() - cap));

        // Quiet: nobody is talking. Nothing to read unless a line is in
        // progress; then it is read once more with its last moment and is done
        if (quiet && partial.empty()) {
            const size_t keep = size_t(kRate) * kKeepMs / 1000;
            if (window.size() > keep) window.erase(window.begin(), window.end() - long(keep));
            continue;
        }

        // A last scrap of sound (the stream ended a moment after it began):
        // whisper.cpp 1.9.5 and 1.9.6 read past a buffer under 201 samples
        // (CVE-2026-17512, unfixed upstream), and a tenth of a second holds no word
        if (window.size() < size_t(kRate) / 10) continue;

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
        wp.temperature_inc = 0.0f;   // one pass; a second, warmer one doubles the wait
        // Whisper reads 30 s at a time; the window is never longer than 10 s,
        // so its encoder looks at about 15 s instead (half the work, the same words)
        wp.audio_ctx = 768;

        const auto s0 = std::chrono::steady_clock::now();
        if (whisper_full(ctx, wp, window.data(), int(window.size())) != 0) { fail("The speech engine stopped."); break; }
        const long took = long(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - s0).count());
        std::string text;
        for (int i = 0; i < whisper_full_n_segments(ctx); ++i) text += whisper_full_get_segment_text(ctx, i);
        text = tidy(text);
        partial = text;
        if (!text.empty() && !quiet && !say("{\"text\":\"" + escape(text) + "\",\"final\":false,\"ms\":" + std::to_string(took) +
                                  ",\"seconds\":" + std::to_string(window.size() / kRate) + "}")) break;

        // Keep up: a step a little longer than reading takes, between 1 and 5 s
        stepMs = std::clamp(int(took * 1.25), 1000, 5000);

        // A full window, or a pause: the line is final; the next starts with its last moment
        if (quiet || window.size() >= size_t(kRate) * kLengthMs / 1000) {
            if (!partial.empty() && !say("{\"text\":\"" + escape(partial) + "\",\"final\":true}")) break;
            partial.clear();
            const size_t keep = size_t(kRate) * kKeepMs / 1000;
            window.erase(window.begin(), window.end() - long(keep));
        }
    }
    if (!partial.empty()) say("{\"text\":\"" + escape(partial) + "\",\"final\":true}");
    whisper_free(ctx);
    return 0;
}
