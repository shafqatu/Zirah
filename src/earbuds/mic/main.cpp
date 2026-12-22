// SPDX-License-Identifier: MIT
// Copyright (c) 2026 the Zirah project. MIT, not Zirah's GPL, so it may load
// Fraunhofer's libfdk-aac (the "aac" add-on): src/earbuds/mic/LICENSE.mit
// zirah-earbuds-mic NAME: the AirPods' own microphone as one of this
// computer's microphones, while music stays in stereo. Started by
// zirah-earbuds, which hands it the sound the AirPods send (standard input: 2
// bytes of length, then one piece) and hears from it whether an app has the
// microphone open (standard output: "open", "closed"). It ends when its input
// does. It opens nothing else: no files, no network (its own AppArmor walls).
#include "voice.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <string>
#include <unistd.h>

using namespace earbuds;

namespace
{
struct Program {
    pw_main_loop *loop = nullptr;
    pw_stream *stream = nullptr;
    spa_hook listener{};
    Voice voice;
    Ring ring;
    std::vector<uint8_t> in;
    std::vector<float> samples;
    bool open = false;
    int code = 0;

    void end(int why) { code = why; pw_main_loop_quit(loop); }
    void say(bool now)
    {
        if (now == open) return;
        open = now;
        if (open) ring.clear();
        std::puts(open ? "open" : "closed");
        std::fflush(stdout);
    }
};

void onProcess(void *data)
{
    auto *p = static_cast<Program *>(data);
    pw_buffer *b = pw_stream_dequeue_buffer(p->stream);
    if (!b) return;
    spa_data &d = b->buffer->datas[0];
    if (d.data) {
        uint32_t n = d.maxsize / sizeof(float);
        if (b->requested) n = std::min<uint32_t>(n, uint32_t(b->requested));
        p->ring.read(static_cast<float *>(d.data), n);
        d.chunk->offset = 0;
        d.chunk->stride = sizeof(float);
        d.chunk->size = n * sizeof(float);
    }
    pw_stream_queue_buffer(p->stream, b);
}

void onState(void *data, pw_stream_state, pw_stream_state state, const char *error)
{
    auto *p = static_cast<Program *>(data);
    if (state == PW_STREAM_STATE_ERROR || (state == PW_STREAM_STATE_UNCONNECTED && p->stream)) {
        std::fprintf(stderr, "zirah-earbuds-mic: PipeWire is gone%s%s\n", error ? ": " : "", error ? error : "");
        p->end(3);                           // (started again by the service)
        return;
    }
    p->say(state == PW_STREAM_STATE_STREAMING);
}

void onInput(void *data, int fd, uint32_t mask)
{
    auto *p = static_cast<Program *>(data);
    uint8_t b[16384];
    const ssize_t n = (mask & SPA_IO_IN) ? ::read(fd, b, sizeof b) : 0;
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n <= 0) { p->end(0); return; }
    p->in.insert(p->in.end(), b, b + n);
    size_t at = 0;
    p->samples.clear();
    while (p->in.size() - at >= 2) {
        const size_t len = p->in[at] | size_t(p->in[at + 1]) << 8;
        if (len > 2048) { p->end(2); return; }        // (never from the service)
        if (p->in.size() - at - 2 < len) break;
        if (p->open && len) p->voice.piece(p->in.data() + at + 2, int(len), p->samples);
        at += 2 + len;
    }
    p->in.erase(p->in.begin(), p->in.begin() + long(at));
    if (!p->samples.empty()) p->ring.write(p->samples);
}
}

int main(int argc, char **argv)
{
    std::string name = argc > 1 ? std::string(argv[1]).substr(0, 320) : std::string("AirPods");
    // The name it's remembered by (which microphone the person picked last)
    std::string node = "zirah_earbuds.";
    for (char c : name) node += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';

    pw_init(nullptr, nullptr);
    Program p;
    if (!p.voice.ok()) { std::fputs("zirah-earbuds-mic: no AAC decoder: the \"aac\" add-on (Fraunhofer's libfdk-aac) isn't there\n", stderr); return 2; }
    p.loop = pw_main_loop_new(nullptr);
    static const pw_stream_events events = [] {
        pw_stream_events e{};
        e.version = PW_VERSION_STREAM_EVENTS;
        e.state_changed = onState;
        e.process = onProcess;
        return e;
    }();
    pw_stream *s = pw_stream_new_simple(
        pw_main_loop_get_loop(p.loop), node.c_str(),
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CLASS, "Audio/Source", PW_KEY_NODE_NAME, node.c_str(), PW_KEY_NODE_DESCRIPTION,
                          (name + " microphone").c_str(), PW_KEY_APP_NAME, "Zirah", "audio.position", "MONO",
                          // Before a headset's ordinary microphone (about 2000), so apps that take "the" microphone
                          // take this one; a microphone the person picked still comes first
                          "priority.session", "3100", "device.icon-name", "audio-headset", nullptr),
        &events, &p);
    if (!s) { std::fputs("zirah-earbuds-mic: no PipeWire\n", stderr); return 3; }
    p.stream = s;
    uint8_t buffer[512];
    spa_pod_builder b{};
    spa_pod_builder_init(&b, buffer, sizeof buffer);
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_F32;
    info.rate = kVoiceRate;
    info.channels = 1;
    info.position[0] = SPA_AUDIO_CHANNEL_MONO;
    const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
    if (pw_stream_connect(s, PW_DIRECTION_OUTPUT, PW_ID_ANY, pw_stream_flags(PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS), params, 1) < 0) {
        std::fputs("zirah-earbuds-mic: PipeWire wants no microphone\n", stderr);
        return 3;
    }
    ::fcntl(STDIN_FILENO, F_SETFL, ::fcntl(STDIN_FILENO, F_GETFL) | O_NONBLOCK);
    pw_loop_add_io(pw_main_loop_get_loop(p.loop), STDIN_FILENO, SPA_IO_IN | SPA_IO_HUP | SPA_IO_ERR, false, onInput, &p);
    const auto quit = [](void *data, int) { static_cast<Program *>(data)->end(0); };
    pw_loop_add_signal(pw_main_loop_get_loop(p.loop), SIGTERM, quit, &p);
    pw_loop_add_signal(pw_main_loop_get_loop(p.loop), SIGINT, quit, &p);
    pw_main_loop_run(p.loop);
    p.stream = nullptr;
    pw_stream_destroy(s);
    pw_main_loop_destroy(p.loop);
    pw_deinit();
    return p.code;
}
