#include "stream.h"
#include "control.h"
#include "tilepng.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <linux/input-event-codes.h>
#include <poll.h>

#include <algorithm>
#include <chrono>

namespace zrd
{
namespace
{
int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

uint32_t buttonOf(uint8_t b)
{
    switch (b) {
    case 1: return BTN_LEFT;
    case 2: return BTN_MIDDLE;
    case 3: return BTN_RIGHT;
    case 8: return BTN_SIDE;
    case 9: return BTN_EXTRA;
    default: return 0;
    }
}

constexpr int64_t kQuietMs = 300;   // still this long: sent again exactly
}

Stream::Stream(Screen &screen, H264 &h264, Keys &keys, Control &control, media::Link &link, const Options &options)
    : m_screen(screen), m_h264(h264), m_keys(keys), m_control(control), m_link(link), m_options(options)
{
    m_tiles.reset(screen.width(), screen.height());
}

void Stream::end(const char *why)
{
    if (m_ending) return;
    m_ending = true;
    m_why = why;
}

void Stream::fromLine(const media::Message &m)
{
    const std::vector<uint8_t> &b = m.body;
    switch (m.kind) {
    case media::kGo:
        if (m_going || b.empty()) return;
        m_going = true;
        m_using = b[0] == 1 && m_options.mayUse;
        if (m_using && !m_screen.startInput(m_keys.keymapText())) m_using = false;
        m_control.send("live", QJsonObject{{QStringLiteral("encoder"), QString::fromLatin1(m_h264.name())},
                                           {QStringLiteral("fps"), m_options.fps},
                                           {QStringLiteral("can"), m_using ? QStringLiteral("use") : QStringLiteral("see")}});
        // The first picture: all of it, whether anything changes or not
        m_refresh = true;
        return;
    case media::kCredit:
        if (b.size() >= 2) m_credit = std::min(m_credit + media::get16(b.data()), 3);
        return;
    case media::kRate:
        if (b.size() >= 4 && m_h264.setRate(int(media::get32(b.data())), nowMs())) m_key = true;
        return;
    case media::kRefresh: m_refresh = true; return;
    case media::kMode:
        if (!b.empty()) m_sharp = b[0] == 0;
        return;
    case media::kStop: end("app"); return;
    default: break;
    }
    if (!m_using) return;
    switch (m.kind) {
    case media::kKey:
        if (b.size() >= 3) {
            const uint32_t code = media::get16(b.data());
            const bool down = b[2] != 0;
            if (code == 0 || code > KEY_MAX) return;
            const Keys::Mods before = m_keys.mods();
            const Keys::Mods mods = m_keys.press(code, down);
            m_screen.key(code, down);
            if (mods.depressed != before.depressed || mods.latched != before.latched || mods.locked != before.locked || mods.group != before.group)
                m_screen.modifiers(mods.depressed, mods.latched, mods.locked, mods.group);
        }
        break;
    case media::kPointer:
        if (b.size() >= 8) m_screen.move(int32_t(media::get32(b.data())), int32_t(media::get32(b.data() + 4)));
        break;
    case media::kButton:
        if (b.size() >= 2)
            if (const uint32_t button = buttonOf(b[0])) m_screen.button(button, b[1] != 0);
        break;
    case media::kWheel:
        if (b.size() >= 4) {
            const int16_t dx = int16_t(media::get16(b.data())), dy = int16_t(media::get16(b.data() + 2));
            if (dy) m_screen.scroll(false, dy / 120.0);
            if (dx) m_screen.scroll(true, dx / 120.0);
        }
        break;
    default: break;
    }
}

void Stream::fromShell()
{
    QByteArray kind;
    QJsonObject body;
    while (m_control.receive(kind, body))
        if (kind == "stop") end("stopped");
    if (m_control.closed()) end("shell");
}

void Stream::want()
{
    if (!m_going || m_ending || m_failed || m_credit <= 0) return;
    // Asked for the whole picture again (a frame the app lost): the one it has (the
    // next picture goes into the other buffer, so this one stays as it is meanwhile)
    if (m_refresh && m_screen.latest().data) {
        m_refresh = false;
        const Frame &f = m_screen.latest();
        sendFrame(f, {Rect{0, 0, f.width, f.height}}, true);
        return;
    }
    if (!m_screen.capturing() && nowMs() >= m_retryAt)
        m_screen.capture([this](const Frame &f) { ready(f); }, [this] { m_failed = true; });
}

void Stream::resized(int w, int h)
{
    m_h264.open(w, h, m_options.fps, m_h264.rate());
    m_tiles.reset(w, h);
    m_key = true;
    std::vector<uint8_t> b;
    media::put16(b, uint16_t(w));
    media::put16(b, uint16_t(h));
    m_link.send(media::kScreen, b);
}

void Stream::ready(const Frame &frame)
{
    if (frame.width != m_h264.sourceWidth() || frame.height != m_h264.sourceHeight()) resized(frame.width, frame.height);
    const bool key = m_key || m_refresh;
    m_refresh = false;
    sendFrame(frame, key ? std::vector<Rect>{Rect{0, 0, frame.width, frame.height}} : simplify(frame.damage, frame.width, frame.height), key);
}

void Stream::sendFrame(const Frame &f, const std::vector<Rect> &damage, bool key)
{
    if (!m_h264.isOpen()) return;
    std::vector<uint8_t> bits;
    const auto t0 = std::chrono::steady_clock::now();
    if (!m_h264.encode(f.data, f.stride, f.format, key, bits)) return;
    m_encodeMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    m_key = false;
    m_credit = std::max(m_credit - 1, -1);
    std::vector<uint8_t> body;
    const size_t count = std::min<size_t>(damage.size(), 512);
    body.reserve(5 + 2 + count * 8 + bits.size());
    media::put32(body, ++m_number);
    body.push_back(key ? 1 : 0);
    media::put16(body, uint16_t(count));
    for (size_t i = 0; i < count; ++i) {
        const Rect &r = damage[i];
        media::put16(body, uint16_t(r.x));
        media::put16(body, uint16_t(r.y));
        media::put16(body, uint16_t(r.w));
        media::put16(body, uint16_t(r.h));
    }
    body.insert(body.end(), bits.begin(), bits.end());
    m_bytes += body.size();
    ++m_frames;
    m_link.send(media::kFrame, body);
    const int64_t now = nowMs();
    m_lastFrame = now;
    for (const Rect &r : damage) {
        m_tiles.touch(r, now);
        m_tiles.sentLossy(r);
    }
}

void Stream::sendTiles()
{
    const int64_t now = nowMs();
    if (!m_sharp || !m_going || m_number == 0 || now - m_lastTiles < 200 || !m_tiles.anyLossy()) return;
    // (not while frames still wait to go: tiles are the least of it)
    if (m_link.queued() > 256 * 1024) return;
    const Frame &f = m_screen.latest();
    if (!f.data || f.width != m_tiles.width || f.height != m_tiles.height) return;
    const std::vector<Rect> settled = m_tiles.settled(now, kQuietMs);
    if (settled.empty()) return;
    m_lastTiles = now;
    // About a second of the line's speed at a time; the rest at the next turn
    const size_t budget = std::max<size_t>(size_t(m_h264.rate()) * 1000 / 8, 48 * 1024);
    std::vector<uint8_t> body, png;
    media::put32(body, m_number);
    media::put16(body, 0);
    uint16_t count = 0;
    for (Rect r : settled) {
        // Big parts in bands of whole tiles, so each fits the budget on its own
        for (int y = r.y; y < r.bottom(); y += Tiles::kSize * 4) {
            const Rect band{r.x, y, r.w, std::min(Tiles::kSize * 4, r.bottom() - y)};
            if (body.size() >= budget && count > 0) break;
            if (!zrd::png(f, band, png)) continue;
            media::put16(body, uint16_t(band.x));
            media::put16(body, uint16_t(band.y));
            media::put16(body, uint16_t(band.w));
            media::put16(body, uint16_t(band.h));
            media::put32(body, uint32_t(png.size()));
            body.insert(body.end(), png.begin(), png.end());
            m_tiles.sentLossless(band);
            ++count;
        }
        if (body.size() >= budget) break;
    }
    if (!count) return;
    body[4] = uint8_t(count >> 8);
    body[5] = uint8_t(count);
    m_tileBytes += body.size();
    m_link.send(media::kTiles, body);
}

void Stream::stats()
{
    const int64_t now = nowMs();
    if (now - m_lastStats < 1000) return;
    const double secs = m_lastStats ? (now - m_lastStats) / 1000.0 : 1.0;
    m_lastStats = now;
    if (!m_going) return;
    m_control.send("stats", QJsonObject{{QStringLiteral("fps"), int(m_frames / secs + 0.5)},
                                        {QStringLiteral("kbps"), qint64((m_bytes + m_tileBytes) * 8 / 1000 / secs)},
                                        {QStringLiteral("aimKbps"), m_h264.rate()},
                                        {QStringLiteral("encodeMs"), m_frames ? m_encodeMs / m_frames : 0.0},
                                        {QStringLiteral("frames"), qint64(m_number)}});
    m_frames = 0;
    m_bytes = m_tileBytes = 0;
    m_encodeMs = 0;
}

int Stream::run()
{
    m_link.send(media::kHello, QJsonDocument(QJsonObject{{QStringLiteral("width"), m_screen.width()},
                                                         {QStringLiteral("height"), m_screen.height()},
                                                         {QStringLiteral("encoder"), QString::fromLatin1(m_h264.name())},
                                                         {QStringLiteral("codec"), QString::fromStdString(m_h264.codec())},
                                                         {QStringLiteral("fps"), m_options.fps}})
                                       .toJson(QJsonDocument::Compact)
                                       .toStdString());
    std::vector<media::Message> in;
    while (!m_ending) {
        want();
        sendTiles();
        stats();
        m_screen.flush();
        m_screen.prepare();
        pollfd p[3] = {{m_screen.fd(), POLLIN, 0}, {m_link.fd(), short(POLLIN | (m_link.pending() ? POLLOUT : 0)), 0}, {m_control.fd(), POLLIN, 0}};
        const int timeout = m_tiles.anyLossy() ? 100 : 1000;
        const int n = poll(p, 3, timeout);
        if (!m_screen.dispatch(n > 0 && (p[0].revents & POLLIN))) {
            end("screen");
            break;
        }
        if (m_failed) {
            // The compositor couldn't make a picture (the screen went off, a new size): again in a moment
            m_failed = false;
            m_retryAt = nowMs() + 100;
        }
        if (n <= 0) continue;
        if (p[1].revents & POLLOUT) m_link.flush();
        if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            in.clear();
            if (!m_link.read(in)) end("line");
            for (const media::Message &m : in) fromLine(m);
        }
        if (p[2].revents & (POLLIN | POLLHUP | POLLERR)) fromShell();
    }
    // Let go of every key and button still down
    m_screen.stopInput();
    m_screen.flush();
    for (int i = 0; i < 20 && m_link.pending() && m_link.flush(); ++i) poll(nullptr, 0, 10);
    m_control.send("bye", QJsonObject{{QStringLiteral("why"), QString::fromStdString(m_why)}});
    return 0;
}
}
