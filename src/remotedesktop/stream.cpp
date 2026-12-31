#include "stream.h"
#include "control.h"
#include "tilepng.h"

#include <QJsonArray>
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
    // Feed 0, the app's own window: the first screen (covered: the twin of
    // the leftmost real one; else the leftmost), with the encoder main()
    // opened at its size (HELLO tells the app that size)
    auto f = std::make_unique<Feed>();
    f->h264 = &m_h264;
    const std::vector<ScreenInfo> screens = m_screen.screens();
    if (!screens.empty()) f->screen = screens.front().name;
    f->tiles.reset(screen.width(), screen.height());
    f->kbps = m_h264.rate();
    f->told = true;
    m_feeds.push_back(std::move(f));
}

void Stream::end(const char *why)
{
    if (m_ending) return;
    m_ending = true;
    m_why = why;
}

Stream::Feed *Stream::feed(int index)
{
    return index >= 0 && size_t(index) < m_feeds.size() ? m_feeds[size_t(index)].get() : nullptr;
}

// Feed 0's messages are the ones the app has always had; the others' say which feed
void Stream::send(Feed &f, uint8_t kind0, uint8_t kindN, const std::vector<uint8_t> &body)
{
    if (f.index == 0) {
        m_link.send(kind0, body);
        return;
    }
    std::vector<uint8_t> b(body.size() + 1);
    b[0] = uint8_t(f.index);
    std::copy(body.begin(), body.end(), b.begin() + 1);
    m_link.send(kindN, b);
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
        for (auto &f : m_feeds)
            if (f) f->refresh = true;
        return;
    case media::kCredit:
        if (b.size() >= 2) m_credit = std::min(m_credit + media::get16(b.data()), 3);
        return;
    case media::kRate:
        if (b.size() < 4) return;
        m_kbps = int(media::get32(b.data()));
        share();
        return;
    case media::kView:
        // (only the twins are drawn at the app's size: this computer's own
        // screens never; and not for see only: the desktop is laid out again)
        if (b.size() >= 6 && m_using && m_screen.covered())
            if (Feed *f = feed(b.size() >= 7 ? b[6] : 0)) f->view.ask(media::get16(b.data()), media::get16(b.data() + 2), media::get16(b.data() + 4) / 120.0, nowMs());
        return;
    case media::kShow:
        m_showWanted = b;
        m_showPending = true;
        showDue();
        return;
    case media::kRefresh:
        if (Feed *f = feed(b.empty() ? 0 : b[0])) f->refresh = true;
        return;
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
        // (in the picture of that feed's window: on the screen it shows)
        if (b.size() >= 8)
            if (Feed *f = feed(b.size() >= 9 ? b[8] : 0); f && !f->screen.empty()) {
                const Frame &pic = m_screen.latest(f->index);
                const bool known = f->fresh && pic.width > 0;
                m_screen.move(f->screen, int32_t(media::get32(b.data())), int32_t(media::get32(b.data() + 4)), known ? pic.width : 0, known ? pic.height : 0);
            }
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
    while (m_control.receive(kind, body)) {
        if (kind == "stop") end("stopped");
        // Covered, the twins again: a screen plugged in here meanwhile has one
        // of its own now. Only while covered, and never none (none would be
        // this computer's own screens instead); the app hears it as SCREENS
        // (screensChanged())
        else if (kind == "screens" && m_screen.covered()) {
            std::vector<std::string> names;
            for (const QJsonValue &v : body.value(QLatin1String("screens")).toArray())
                if (const std::string n = v.toString().toStdString(); !n.empty() && n.size() < 64) names.push_back(n);
            if (!names.empty() && names.size() <= 16) m_screen.want(names);
        }
    }
    if (m_control.closed()) end("shell");
}

// ---- several screens ------------------------------------------------------------------------

// The screen each of the app's windows shows: [u8 count, then each one's
// screen, by its place in kScreens]. Any number wrong, or a screen twice:
// nothing changes (the app is told what is, again). Seeing another screen
// moves nothing there, so see only may too
void Stream::show(const std::vector<uint8_t> &body)
{
    const std::vector<ScreenInfo> screens = m_screen.screens();
    const size_t n = body.empty() ? 0 : body[0];
    bool fine = n >= 1 && n <= size_t(kMostFeeds) && body.size() >= 1 + n;
    for (size_t i = 0; fine && i < n; ++i) {
        if (body[1 + i] >= screens.size()) fine = false;
        for (size_t j = 0; fine && j < i; ++j)
            if (body[1 + j] == body[1 + i]) fine = false;
    }
    if (!fine) {
        tell();
        return;
    }
    // Windows gone (out of full screen): their feeds, encoders and pictures with them
    for (size_t i = n; i < m_feeds.size(); ++i) {
        if (!m_feeds[i]) continue;
        m_screen.forget(int(i));
        m_feeds[i].reset();
    }
    m_feeds.resize(n);
    for (size_t i = 0; i < n; ++i) {
        if (!m_feeds[i]) {
            auto f = std::make_unique<Feed>();
            f->index = int(i);
            f->own = std::make_unique<H264>();
            if (m_h264.hasChip()) f->own->shareChip(m_h264);
            f->h264 = f->own.get();
            f->refresh = m_going;
            m_feeds[i] = std::move(f);
        }
        look(*m_feeds[i], screens[body[1 + i]].name);
    }
    share();
    tell();
}

void Stream::showDue()
{
    if (!m_showPending || nowMs() < m_showAt) return;
    m_showPending = false;
    m_showAt = nowMs() + kShowGapMs;
    show(m_showWanted);
}

void Stream::look(Feed &f, const std::string &screen)
{
    if (f.screen == screen) return;
    m_screen.cancel(f.index);
    f.screen = screen;
    f.kept = Kept{};
    f.tiles.reset(0, 0);
    f.key = true;
    f.told = false;
    f.fresh = false;
    f.failed = false;
    f.retryAt = 0;
    // (its window's size again, for this twin: covered, each one the size of the window showing it)
    f.view.again();
}

// A screen came or went, or has another size: a window on one that went shows
// the first one now (the app's own), or closes (one of its others)
void Stream::screensChanged()
{
    if (!m_screen.changed()) return;
    const std::vector<ScreenInfo> screens = m_screen.screens();
    for (auto &f : m_feeds) {
        if (!f || m_screen.has(f->screen)) continue;
        if (f->index == 0) {
            look(*f, screens.empty() ? std::string() : screens.front().name);
            f->refresh = m_going;
        } else {
            m_screen.forget(f->index);
            f.reset();
        }
    }
    // (told first: a window whose screen went hears -1, the last one too;
    // after that the closed window is no longer one, and is left out)
    tell();
    while (m_feeds.size() > 1 && !m_feeds.back()) m_feeds.pop_back();
    share();
}

// What the app may show, and what each of its windows does (-1: that one has
// none now, close it); the shell hears which twins they are (it sets only
// those to a window's size)
void Stream::tell()
{
    const std::vector<ScreenInfo> screens = m_screen.screens();
    QJsonArray list, shown, names;
    for (const ScreenInfo &s : screens) list.append(QJsonObject{{QStringLiteral("width"), s.width}, {QStringLiteral("height"), s.height}});
    for (const auto &f : m_feeds) {
        int at = -1;
        for (size_t i = 0; f && i < screens.size(); ++i)
            if (screens[i].name == f->screen) at = int(i);
        shown.append(at);
        if (at >= 0) names.append(QString::fromStdString(f->screen));
    }
    m_link.send(media::kScreens, QJsonDocument(QJsonObject{{QStringLiteral("screens"), list}, {QStringLiteral("shown"), shown}})
                                     .toJson(QJsonDocument::Compact)
                                     .toStdString());
    if (m_screen.covered()) m_control.send("showing", QJsonObject{{QStringLiteral("screens"), names}});
}

// The line's speed, shared by the pictures' sizes (one window: all of it)
void Stream::share()
{
    const auto pixels = [](const Feed &f) { return double(std::max(f.tiles.width, 1)) * double(std::max(f.tiles.height, 1)); };
    double all = 0;
    for (const auto &f : m_feeds)
        if (f) all += pixels(*f);
    const int64_t now = nowMs();
    for (auto &f : m_feeds) {
        if (!f) continue;
        f->kbps = std::max(150, int(double(m_kbps) * pixels(*f) / std::max(all, 1.0)));
        f->view.rate(f->kbps, now);
        // (the chip's encoder, made again for a new speed, starts with a key
        // frame; the app's picture and its sharp tiles are still right, so it
        // carries only what changed, and the tiles stay)
        if (f->h264->setRate(f->kbps, now)) f->rekey = true;
    }
}

// ---- pictures -------------------------------------------------------------------------------

void Stream::want()
{
    // (set again below only while the frame rate holds a next picture back:
    // left over, the loop would poll without waiting)
    m_nextAt = 0;
    if (!m_going || m_ending) return;
    const size_t n = m_feeds.size();
    for (size_t i = 0; i < n; ++i) {
        Feed *f = m_feeds[(m_turn + i) % n].get();
        if (!f) continue;
        want(*f);
        if (f->nextAt && (!m_nextAt || f->nextAt < m_nextAt)) m_nextAt = f->nextAt;
    }
    m_turn = (m_turn + 1) % std::max<size_t>(n, 1);
}

void Stream::want(Feed &f)
{
    f.nextAt = 0;
    if (f.failed || m_credit <= 0 || f.screen.empty()) return;
    // Asked for the whole picture again (a frame the app lost): the one it has (the
    // next picture goes into the other buffer, so this one stays as it is meanwhile)
    const Frame &have = m_screen.latest(f.index);
    if (f.refresh && f.fresh && have.data && f.told) {
        f.refresh = false;
        f.kept.keepAll(have);
        sendFrame(f, have, {Rect{0, 0, have.width, have.height}}, true);
        return;
    }
    if (m_screen.capturing(f.index)) return;
    // (after a picture the compositor couldn't make, a new size: the loop
    // waits until then, not its usual second)
    if (nowMs() < f.retryAt) {
        f.nextAt = f.retryAt;
        return;
    }
    // No more pictures than the frame rate the encoder was opened with (30 without
    // a chip, 60 with one): a screen of 75 or 120 Hz, or a pointer moving, would
    // give more, each one smaller than the encoder's rate planned, and the
    // computer would encode pictures nobody needs. Asked for on a steady beat
    // (a picture comes at the screen's next change after it's asked for), so the
    // rate is the encoder's, not less; after a pause the beat starts again
    const int64_t now = nowMs(), gap = 1000 / std::max(m_options.fps, 1), due = f.askedAt + gap;
    if (now < due) {
        f.nextAt = due;
        return;
    }
    f.askedAt = now - due < gap ? due : now;
    Feed *fp = &f;
    // (its first picture of this screen at once: a still screen, switched to,
    // would otherwise send nothing until something there changes; seen 31 Dec 2026)
    m_screen.capture(f.index, f.screen, [this, fp](const Frame &frame) { ready(*fp, frame); }, [fp] { fp->failed = true; }, !f.fresh);
}

void Stream::view()
{
    if (!m_going || m_ending) return;
    for (auto &f : m_feeds) {
        if (!f || f->screen.empty()) continue;
        const std::optional<ViewSize> v = f->view.due(nowMs());
        if (!v) continue;
        m_control.send("view", QJsonObject{{QStringLiteral("screen"), QString::fromStdString(f->screen)},
                                           {QStringLiteral("width"), v->width},
                                           {QStringLiteral("height"), v->height},
                                           {QStringLiteral("scale"), v->scale}});
    }
}

void Stream::resized(Feed &f, int w, int h)
{
    f.tiles.reset(w, h);
    // (the speed shared again by the pictures' sizes, before the encoder takes its share)
    if (m_feeds.size() > 1) share();
    if (w != f.h264->sourceWidth() || h != f.h264->sourceHeight() || !f.h264->isOpen()) f.h264->open(w, h, m_options.fps, f.kbps);
    f.key = true;
    f.told = true;
    std::vector<uint8_t> b;
    media::put16(b, uint16_t(w));
    media::put16(b, uint16_t(h));
    send(f, media::kScreen, media::kFeedScreen, b);
    tell();
}

void Stream::ready(Feed &f, const Frame &frame)
{
    f.fresh = true;
    if (!f.told || frame.width != f.h264->sourceWidth() || frame.height != f.h264->sourceHeight()) resized(f, frame.width, frame.height);
    const bool whole = f.key || f.refresh;
    f.refresh = false;
    if (whole) {
        f.kept.keepAll(frame);
        sendFrame(f, frame, {Rect{0, 0, frame.width, frame.height}}, true);
        return;
    }
    // Only what differs from the picture sent before (tiles.h, Kept); nothing
    // at all (a window drew itself again as it was): no frame. A key frame the
    // chip's encoder needs (rekey) waits for the next change: until then the
    // app's picture is right
    const std::vector<Rect> changed = f.kept.changed(frame);
    if (changed.empty()) return;
    sendFrame(f, frame, simplify(changed, frame.width, frame.height), f.rekey);
}

void Stream::sendFrame(Feed &f, const Frame &frame, const std::vector<Rect> &damage, bool key)
{
    if (!f.h264->isOpen()) return;
    std::vector<uint8_t> bits;
    const auto t0 = std::chrono::steady_clock::now();
    if (!f.h264->encode(frame.data, frame.stride, frame.format, key, bits)) return;
    m_encodeMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    f.key = false;
    if (key) f.rekey = false;
    m_credit = std::max(m_credit - 1, -1);
    std::vector<uint8_t> body;
    const size_t count = std::min<size_t>(damage.size(), 512);
    body.reserve(5 + 2 + count * 8 + bits.size());
    media::put32(body, ++f.number);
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
    send(f, media::kFrame, media::kFeedFrame, body);
    bank(f, -double(body.size()));
    const int64_t now = nowMs();
    f.lastFrame = now;
    for (const Rect &r : damage) {
        f.tiles.stillComing(r, now);
        f.tiles.touch(r, now);
        f.tiles.sentLossy(r);
    }
}

// The tiles' share of the line: the feed's speed, less what its frames took.
// Frames always go first; the tiles get what they leave, a little at a time,
// so the two together stay within the line's speed (beyond it, a slow line's
// queue would fill and every move would wait behind the tiles, seconds on
// 1 Mbit/s)
void Stream::bank(Feed &f, double bytes)
{
    const int64_t now = nowMs();
    const double perMs = double(f.h264->rate()) / 8.0;   // kbps → bytes a millisecond
    f.bank = std::min(f.bank + perMs * double(now - f.bankAt), perMs * 250) + bytes;
    f.bankAt = now;
}

void Stream::sendTiles(Feed &f)
{
    const int64_t now = nowMs();
    if (!m_sharp || !m_going || f.number == 0 || now - f.lastTiles < 100 || !f.tiles.anyLossy()) return;
    // (not while frames still wait to go: tiles are the least of it)
    if (m_link.queued() > 256 * 1024) return;
    // On a slow line too, slowly (the bank keeps them within the line's speed):
    // until 31 Dec 2026 none went below 300 kbit/s, and a picture made blurry
    // by a low speed stayed blurry
    bank(f, 0);
    if (f.bank <= 0) return;
    const Frame &pic = m_screen.latest(f.index);
    if (!f.fresh || !pic.data || pic.width != f.tiles.width || pic.height != f.tiles.height) return;
    const std::vector<Rect> settled = f.tiles.settled(now, kQuietMs);
    if (settled.empty()) return;
    f.lastTiles = now;
    // What the bank has, at most a tenth of a second of the line; the rest at the next turn
    const int rate = f.h264->rate();
    const size_t budget = size_t(std::min(f.bank, double(rate) * 100 / 8));
    // Below 600 kbit/s single tiles (64 × 64): a frame behind one waits less
    const int across = rate < 600 ? 1 : 4;
    std::vector<uint8_t> body, png;
    media::put32(body, f.number);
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
                if (!zrd::png(pic, band, png)) continue;
                media::put16(body, uint16_t(band.x));
                media::put16(body, uint16_t(band.y));
                media::put16(body, uint16_t(band.w));
                media::put16(body, uint16_t(band.h));
                media::put32(body, uint32_t(png.size()));
                body.insert(body.end(), png.begin(), png.end());
                f.tiles.sentLossless(band, now);
                ++count;
            }
        }
        if (full || body.size() >= budget) break;
    }
    if (!count) return;
    body[4] = uint8_t(count >> 8);
    body[5] = uint8_t(count);
    m_tileBytes += body.size();
    send(f, media::kTiles, media::kFeedTiles, body);
    bank(f, -double(body.size()));
}

void Stream::stats()
{
    const int64_t now = nowMs();
    if (now - m_lastStats < 1000) return;
    const double secs = m_lastStats ? (now - m_lastStats) / 1000.0 : 1.0;
    m_lastStats = now;
    if (!m_going) return;
    qint64 frames = 0;
    int feeds = 0;
    for (const auto &f : m_feeds)
        if (f) {
            frames += f->number;
            ++feeds;
        }
    m_control.send("stats", QJsonObject{{QStringLiteral("fps"), int(m_frames / secs + 0.5)},
                                        {QStringLiteral("kbps"), qint64((m_bytes + m_tileBytes) * 8 / 1000 / secs)},
                                        {QStringLiteral("aimKbps"), m_kbps},
                                        {QStringLiteral("encodeMs"), m_frames ? m_encodeMs / m_frames : 0.0},
                                        {QStringLiteral("frames"), frames},
                                        {QStringLiteral("feeds"), feeds}});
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
    // (the screens there are, and that the app's window shows the first)
    tell();
    std::vector<media::Message> in;
    while (!m_ending) {
        showDue();
        screensChanged();
        want();
        view();
        for (auto &f : m_feeds)
            if (f) sendTiles(*f);
        stats();
        m_screen.flush();
        m_screen.prepare();
        pollfd p[3] = {{m_screen.fd(), POLLIN, 0}, {m_link.fd(), short(POLLIN | (m_link.pending() ? POLLOUT : 0)), 0}, {m_control.fd(), POLLIN, 0}};
        bool lossy = false;
        for (const auto &f : m_feeds)
            if (f && f->tiles.anyLossy()) lossy = true;
        int timeout = lossy ? 100 : 1000;
        if (m_nextAt) timeout = int(std::clamp<int64_t>(m_nextAt - nowMs(), 0, timeout));   // the next picture's turn
        if (m_showPending) timeout = int(std::clamp<int64_t>(m_showAt - nowMs(), 0, timeout));
        for (auto &f : m_feeds)
            if (f)
                if (const int64_t at = f->view.nextAt(nowMs())) timeout = int(std::clamp<int64_t>(at - nowMs(), 0, timeout));
        const int n = poll(p, 3, timeout);
        if (!m_screen.dispatch(n > 0 && (p[0].revents & POLLIN))) {
            end("screen");
            break;
        }
        for (auto &f : m_feeds)
            if (f && f->failed) {
                // The compositor couldn't make a picture (the screen went off, a new size): again in a moment
                f->failed = false;
                f->retryAt = nowMs() + 100;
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
