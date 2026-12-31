#include "stream.h"
#include "clippng.h"
#include "control.h"
#include "tilepng.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <linux/input-event-codes.h>
#include <poll.h>

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace zrd
{
namespace
{
int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// An XKB layout or variant name, as the line lets them through (desk.rs
// xkb_name): letters, digits, _ and -, so nothing names a file or a second layout
bool xkbName(const std::string &s, size_t most, bool emptyOk)
{
    if (s.empty()) return emptyOk;
    if (s.size() > most) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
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
// More than this waiting for the line (a key frame is that much and more): the
// sound waits for nothing, so it's dropped meanwhile
constexpr size_t kSoundBacklog = 1 << 20;
}

Stream::Stream(Screen &screen, H264 &h264, Keys &keys, Control &control, media::Link &link, Sound &sound, media::Link &clip,
               const Options &options)
    : m_screen(screen), m_h264(h264), m_keys(keys), m_control(control), m_link(link), m_sound(sound), m_clip(clip), m_options(options)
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
        // (the chip's encoder, made again for a new speed, starts with a key
        // frame; the app's picture and its sharp tiles are still right, so it
        // carries only what changed, and the tiles stay)
        if (b.size() >= 4 && m_h264.setRate(int(media::get32(b.data())), nowMs())) m_rekey = true;
        if (b.size() >= 4) m_sound.setLineKbps(media::get32(b.data()));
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
    case media::kLayout:
    case media::kText:
    case media::kAsk:
    case media::kKey:
    case media::kPointer:
    case media::kButton:
    case media::kWheel:
    case media::kClipboardIn:
    case media::kClipIn:
        // (in order: while text waits to be typed, or to be on the clipboard,
        // what came after it waits too)
        if (m_holdUntil) {
            m_held.push_back(m);
            if (m_held.size() > 2048) letHeldGo();
        } else if (m.kind == media::kLayout || m.kind == media::kText || m.kind == media::kAsk) forWork(m);
        else if (m.kind == media::kClipboardIn || m.kind == media::kClipIn) clipIn(m);
        else input(m);
        return;
    // Sound (sound.h): never held back
    case media::kSoundOn:
        m_sound.setSending(!b.empty() && b[0] == 1 && m_sound.open());
        return;
    case media::kMic:
        m_sound.micDatagram(b.data(), b.size());
        return;
    default: return;
    }
}

void Stream::input(const media::Message &m)
{
    const std::vector<uint8_t> &b = m.body;
    switch (m.kind) {
    case media::kKey:
        if (b.size() >= 3) {
            const uint32_t code = media::get16(b.data());
            const bool down = b[2] != 0;
            if (code == 0 || code > KEY_MAX) return;
            // (xkb counts a key only when the keyboard did: a second press of a
            // modifier would need two releases, and stay down after one)
            if (!m_screen.key(code, down)) return;
            const Keys::Mods before = m_keys.mods();
            const Keys::Mods mods = m_keys.press(code, down);
            if (!m_compositorKeys && (mods.depressed != before.depressed || mods.latched != before.latched || mods.locked != before.locked || mods.group != before.group))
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

void Stream::forWork(const media::Message &m)
{
    const std::vector<uint8_t> &b = m.body;
    if (m.kind == media::kLayout) {
        // Type with the app computer's layout (Zirah has the same ones): this
        // keyboard's own keymap, so the computer's own keyboard keeps its layout
        const QJsonObject o = QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(b.size()))).object();
        const std::string layout = o.value(QLatin1String("layout")).toString().toStdString();
        const std::string variant = o.value(QLatin1String("variant")).toString().toStdString();
        if (!xkbName(layout, 32, false) || !xkbName(variant, 48, true)) return;
        if (layout == m_keys.layout() && variant == m_keys.variant()) {
            m_link.send(media::kLayoutSet, QJsonDocument(QJsonObject{{QStringLiteral("layout"), QString::fromStdString(layout)},
                                                                                         {QStringLiteral("variant"), QString::fromStdString(variant)},
                                                                                         {QStringLiteral("ok"), true}}).toJson(QJsonDocument::Compact).toStdString());
            return;
        }
        const bool ok = m_keys.load(layout, variant, "");
        if (ok) m_screen.setKeymap(m_keys.keymapText());
        m_link.send(media::kLayoutSet, QJsonDocument(QJsonObject{{QStringLiteral("layout"), QString::fromStdString(m_keys.layout())},
                                                                 {QStringLiteral("variant"), QString::fromStdString(m_keys.variant())},
                                                                 {QStringLiteral("ok"), ok}}).toJson(QJsonDocument::Compact).toStdString());
        return;
    }
    if (m.kind == media::kText) {
        // The shell types it (Fcitx, into the text box that has the focus;
        // never a password box)
        const QString text = QString::fromUtf8(reinterpret_cast<const char *>(b.data()), qsizetype(b.size()));
        if (text.isEmpty() || !m_control.send("text", QJsonObject{{QStringLiteral("text"), text}, {QStringLiteral("n"), ++m_textNo}})) return;
        m_holdUntil = nowMs() + 250;
        return;
    }
    if (m.kind == media::kAsk && !b.empty() && b[0] == 1) m_control.send("ask", QJsonObject{{QStringLiteral("what"), QStringLiteral("power")}});
    // The microphone: the shell decides, and says so (fromShell's "mic")
    if (m.kind == media::kAsk && !b.empty() && (b[0] == 2 || b[0] == 3)) {
        if (!m_sound.open()) {
            if (b[0] == 2) micState(false, "error");
            return;
        }
        m_control.send("ask", QJsonObject{{QStringLiteral("what"), QStringLiteral("mic")}, {QStringLiteral("on"), b[0] == 2}});
    }
}

void Stream::micState(bool on, const QString &why)
{
    m_link.send(media::kMicState, QJsonDocument(QJsonObject{{QStringLiteral("on"), on}, {QStringLiteral("why"), why}})
                                      .toJson(QJsonDocument::Compact)
                                      .toStdString());
}

void Stream::letHeldGo()
{
    m_holdUntil = 0;
    m_clipHold = false;
    std::vector<media::Message> held;
    held.swap(m_held);
    for (const media::Message &m : held) {
        if (m_holdUntil) {   // (more text among them: the rest waits again)
            m_held.push_back(m);
            continue;
        }
        if (m.kind == media::kLayout || m.kind == media::kText || m.kind == media::kAsk) forWork(m);
        else if (m.kind == media::kClipboardIn || m.kind == media::kClipIn) clipIn(m);
        else input(m);
    }
}

void Stream::clipIn(const media::Message &m)
{
    const std::vector<uint8_t> &b = m.body;
    std::vector<uint8_t> put;
    if (m.kind == media::kClipboardIn) {
        // Text the app copied, on the control stream (an app before 2026-12-31
        // sends only this): ⌘V/Ctrl+V comes right after it, so what came after
        // waits until the clipboard has it (or half a second)
        if (b.empty()) return;
        put = {0, 0, 0, 0, media::clip::kText};
        put.insert(put.end(), b.begin(), b.end());
    } else {
        // On a stream of its own: the app waits for kClipSet before ⌘V
        if (b.size() < 6) return;
        put = b;
    }
    if (m_clip.fd() < 0 || m_clipGone) {
        if (m.kind == media::kClipIn) m_link.send(media::kClipSet, std::vector<uint8_t>{b[0], b[1], b[2], b[3], 0});
        return;
    }
    // A picture: made again here, behind this program's walls (clippng.h), so
    // an app that pastes it reads a PNG this Zirah wrote, never the other
    // computer's bytes
    if (m.kind == media::kClipIn && b[4] == media::clip::kPng) {
        std::vector<uint8_t> clean;
        if (!cleanPng(b.data() + 5, b.size() - 5, clean)) {
            fprintf(stderr, "zirah-remote-desktop: a picture the app copied isn't one it takes (not a PNG, or too big)\n");
            m_link.send(media::kClipSet, std::vector<uint8_t>{b[0], b[1], b[2], b[3], 0});
            return;
        }
        put.resize(5);
        put.insert(put.end(), clean.begin(), clean.end());
    }
    m_clip.send(media::clip::kPut, put);
    if (m.kind == media::kClipboardIn) {
        m_clipHold = true;
        m_holdUntil = nowMs() + 500;
    }
}

void Stream::fromClip(const media::Message &m)
{
    const std::vector<uint8_t> &b = m.body;
    if (m.kind == media::clip::kCopied && b.size() > 1 && m_using) {
        // Copied here: text as the line has always taken it, a picture for an
        // app that takes them (the line knows)
        if (b[0] == media::clip::kText) m_link.send(media::kClipboard, std::vector<uint8_t>(b.begin() + 1, b.end()));
        else if (b[0] == media::clip::kPng) m_link.send(media::kClipOut, b);
    } else if (m.kind == media::clip::kSet && b.size() >= 5) {
        const uint32_t n = media::get32(b.data());
        if (n == 0) {
            if (m_clipHold) {
                m_clipHold = false;
                letHeldGo();
            }
        } else {
            m_link.send(media::kClipSet, std::vector<uint8_t>(b.begin(), b.begin() + 5));
        }
    }
}

void Stream::fromShell()
{
    QByteArray kind;
    QJsonObject body;
    while (m_control.receive(kind, body)) {
        if (kind == "stop") end("stopped");
        else if (kind == "typed" && m_holdUntil && body.value(QLatin1String("n")).toInt() == m_textNo) letHeldGo();
        else if (kind == "mac-keys" && m_using) {
            // From now on the compositor keeps the modifiers (see stream.h); what
            // was down is let go, so both start from nothing
            m_screen.releaseKeys();
            m_keys.reset();
            m_compositorKeys = body.value(QLatin1String("on")).toBool();
        } else if (kind == "mic" && m_using) {
            // The shell turned the app's microphone on or off here (asked, or from the top bar)
            const bool on = body.value(QLatin1String("on")).toBool() && m_sound.open();
            m_sound.setMic(on);
            const QString why = body.value(QLatin1String("why")).toString();
            micState(on, why.isEmpty() ? QStringLiteral("asked") : why);
        }
    }
    if (m_control.closed()) end("shell");
}

void Stream::want()
{
    // (set again below only while the frame rate holds the next picture back:
    // left over, the loop would poll without waiting)
    m_nextAt = 0;
    if (!m_going || m_ending || m_failed || m_credit <= 0) return;
    // Asked for the whole picture again (a frame the app lost): the one it has (the
    // next picture goes into the other buffer, so this one stays as it is meanwhile)
    if (m_refresh && m_screen.latest().data) {
        m_refresh = false;
        m_heldFrame = false;   // (a picture held back is this one: it goes whole now)
        const Frame &f = m_screen.latest();
        m_kept.keepAll(f);
        sendFrame(f, {Rect{0, 0, f.width, f.height}}, true);
        return;
    }
    // A picture that came after the credit went on the whole one just above (asked
    // for while this one was being made): it goes now, before the next is asked for
    if (m_heldFrame) {
        m_heldFrame = false;
        ready(m_screen.latest());
        return;
    }
    if (m_screen.capturing() || nowMs() < m_retryAt) return;
    // No more pictures than the frame rate the encoder was opened with (30 without
    // a chip, 60 with one): a screen of 75 or 120 Hz, or a pointer moving, would
    // give more, each one smaller than the encoder's rate planned, and the
    // computer would encode pictures nobody needs. Asked for on a steady beat
    // (a picture comes at the screen's next change after it's asked for), so the
    // rate is the encoder's, not less; after a pause the beat starts again
    const int64_t now = nowMs(), gap = 1000 / std::max(m_options.fps, 1), due = m_askedAt + gap;
    if (now < due) {
        m_nextAt = due;
        return;
    }
    m_askedAt = now - due < gap ? due : now;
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
    // Every frame on a credit of the door's. This one was asked for with one, but a
    // whole picture asked for meanwhile can have taken it: it waits for the next
    // (want()). Sent anyway, two frames would reach the door for one credit, and if
    // it gave back only one the picture would stand still for the rest of the session
    if (m_credit <= 0) {
        m_heldFrame = true;
        return;
    }
    if (frame.width != m_h264.sourceWidth() || frame.height != m_h264.sourceHeight()) resized(frame.width, frame.height);
    const bool whole = m_key || m_refresh;
    m_refresh = false;
    if (whole) {
        m_kept.keepAll(frame);
        sendFrame(frame, {Rect{0, 0, frame.width, frame.height}}, true);
        return;
    }
    // Only what differs from the picture sent before (tiles.h, Kept); nothing
    // at all (a window drew itself again as it was): no frame. A key frame the
    // chip's encoder needs (m_rekey) waits for the next change: until then the
    // app's picture is right
    const std::vector<Rect> changed = m_kept.changed(frame);
    if (changed.empty()) return;
    sendFrame(frame, simplify(changed, frame.width, frame.height), m_rekey);
}

void Stream::sendFrame(const Frame &f, const std::vector<Rect> &damage, bool key)
{
    if (!m_h264.isOpen()) return;
    std::vector<uint8_t> bits;
    const auto t0 = std::chrono::steady_clock::now();
    if (!m_h264.encode(f.data, f.stride, f.format, key, bits)) return;
    m_encodeMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    m_key = false;
    if (key) m_rekey = false;
    --m_credit;   // (want() and ready() send only with one)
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
    bank(-double(body.size()));
    const int64_t now = nowMs();
    m_lastFrame = now;
    for (const Rect &r : damage) {
        m_tiles.stillComing(r, now);
        m_tiles.touch(r, now);
        m_tiles.sentLossy(r);
    }
}

// The tiles' share of the line: its speed, less what the frames took. Frames
// always go first; the tiles get what they leave, a little at a time, so the
// two together stay within the line's speed (beyond it, a slow line's queue
// would fill and every move would wait behind the tiles, seconds on 1 Mbit/s)
void Stream::bank(double bytes)
{
    const int64_t now = nowMs();
    const double perMs = double(m_h264.rate()) / 8.0;   // kbps → bytes a millisecond
    m_bank = std::min(m_bank + perMs * double(now - m_bankAt), perMs * 250) + bytes;
    m_bankAt = now;
}

void Stream::sendTiles()
{
    const int64_t now = nowMs();
    if (!m_sharp || !m_going || m_number == 0 || now - m_lastTiles < 100 || !m_tiles.anyLossy()) return;
    // (not while frames still wait to go: tiles are the least of it)
    if (m_link.queued() > 256 * 1024) return;
    // On a slow line too, slowly (the bank keeps them within the line's speed):
    // until 31 Dec 2026 none went below 300 kbit/s, and a picture made blurry
    // by a low speed stayed blurry
    bank(0);
    if (m_bank <= 0) return;
    const Frame &f = m_screen.latest();
    if (!f.data || f.width != m_tiles.width || f.height != m_tiles.height) return;
    const std::vector<Rect> settled = m_tiles.settled(now, kQuietMs);
    if (settled.empty()) return;
    m_lastTiles = now;
    // What the bank has, at most a tenth of a second of the line; the rest at the next turn
    const size_t budget = size_t(std::min(m_bank, double(m_h264.rate()) * 100 / 8));
    // Below 600 kbit/s single tiles (64 × 64): a frame behind one waits less
    const int across = m_h264.rate() < 600 ? 1 : 4;
    std::vector<uint8_t> body, png;
    media::put32(body, m_number);
    media::put16(body, 0);
    uint16_t count = 0;
    for (Rect r : settled) {
        // Big parts in pieces of at most 4 × 1 tiles (256 × 64), so one piece of a
        // photo is a small part of even a slow line's second
        bool full = false;
        for (int y = r.y; y < r.bottom() && !full; y += Tiles::kSize) {
            for (int x = r.x; x < r.right(); x += Tiles::kSize * across) {
                const Rect band{x, y, std::min(Tiles::kSize * across, r.right() - x), std::min(Tiles::kSize, r.bottom() - y)};
                if (body.size() >= budget && count > 0) {
                    full = true;
                    break;
                }
                if (!zrd::png(f, band, png)) continue;
                media::put16(body, uint16_t(band.x));
                media::put16(body, uint16_t(band.y));
                media::put16(body, uint16_t(band.w));
                media::put16(body, uint16_t(band.h));
                media::put32(body, uint32_t(png.size()));
                body.insert(body.end(), png.begin(), png.end());
                m_tiles.sentLossless(band, now);
                ++count;
            }
        }
        if (full || body.size() >= budget) break;
    }
    if (!count) return;
    body[4] = uint8_t(count >> 8);
    body[5] = uint8_t(count);
    m_tileBytes += body.size();
    m_link.send(media::kTiles, body);
    bank(-double(body.size()));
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
        pollfd p[5] = {{m_screen.fd(), POLLIN, 0}, {m_link.fd(), short(POLLIN | (m_link.pending() ? POLLOUT : 0)), 0}, {m_control.fd(), POLLIN, 0},
                       {m_soundGone ? -1 : m_sound.fd(), POLLIN, 0},
                       {m_clipGone ? -1 : m_clip.fd(), short(POLLIN | (m_clip.pending() ? POLLOUT : 0)), 0}};
        int timeout = m_tiles.anyLossy() ? 100 : 1000;
        if (m_nextAt) timeout = int(std::clamp<int64_t>(m_nextAt - nowMs(), 0, timeout));   // the next picture's turn
        if (m_holdUntil) timeout = int(std::clamp<int64_t>(m_holdUntil - nowMs(), 0, timeout));
        const int n = poll(p, 5, timeout);
        if (!m_screen.dispatch(n > 0 && (p[0].revents & POLLIN))) {
            end("screen");
            break;
        }
        if (m_failed) {
            // The compositor couldn't make a picture (the screen went off, a new size): again in a moment
            m_failed = false;
            m_retryAt = nowMs() + 100;
        }
        if (m_holdUntil && nowMs() >= m_holdUntil) letHeldGo();   // the shell didn't say: on all the same
        if (n <= 0) continue;
        if (p[1].revents & POLLOUT) m_link.flush();
        if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            in.clear();
            if (!m_link.read(in)) end("line");
            for (const media::Message &m : in) fromLine(m);
        }
        if (p[2].revents & (POLLIN | POLLHUP | POLLERR)) fromShell();
        if (p[3].revents & (POLLIN | POLLHUP | POLLERR)) {
            std::vector<std::vector<uint8_t>> packets;
            if (!m_sound.read(packets)) m_soundGone = true;
            // (sound that can't go now is no use later: a line that isn't
            // taking what's sent gets none, rather than a growing wait)
            for (const std::vector<uint8_t> &packet : packets)
                if (m_link.queued() < kSoundBacklog) m_link.send(media::kSound, packet);
        }
        if ((p[4].revents & POLLOUT) && !m_clip.flush()) m_clipGone = true;
        if (p[4].revents & (POLLIN | POLLHUP | POLLERR)) {
            in.clear();
            if (!m_clip.read(in)) m_clipGone = true;   // (the shell ended it: no clipboard, nothing else changes)
            for (const media::Message &m : in) fromClip(m);
        }
    }
    // Let go of every key and button still down
    m_screen.stopInput();
    m_screen.flush();
    for (int i = 0; i < 20 && m_link.pending() && m_link.flush(); ++i) poll(nullptr, 0, 10);
    m_control.send("bye", QJsonObject{{QStringLiteral("why"), QString::fromStdString(m_why)}});
    return 0;
}
}
