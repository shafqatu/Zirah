// The keyboard here, which parts of the screen go again exactly, the media
// line's framing, and that H.264 and the PNG tiles come out (make tests APP=remotedesktop)
#include "clippng.h"
#include "encoder.h"
#include "keys.h"
#include "media.h"
#include "place.h"
#include "sound.h"
#include "tilepng.h"
#include "tiles.h"
#include "print/queuecheck.h"
#include "trust.hpp"
#include "view.h"

#include <QProcess>
#include <QTest>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <sstream>
#include <string>
#include <opus/opus.h>
#include <linux/input-event-codes.h>
#include <png.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

namespace
{
void putPng(png_structp png, png_bytep data, size_t n)
{
    auto *out = static_cast<std::vector<uint8_t> *>(png_get_io_ptr(png));
    out->insert(out->end(), data, data + n);
}
void flushPng(png_structp) {}

// A PNG as another computer may make one: RGBA or RGB, with text chunks if asked
std::vector<uint8_t> madePng(const uint8_t *px, uint32_t w, uint32_t h, bool alpha, bool text)
{
    std::vector<uint8_t> out;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png_create_info_struct(png);
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        return {};
    }
    png_set_write_fn(png, &out, putPng, flushPng);
    png_set_IHDR(png, info, w, h, 8, alpha ? PNG_COLOR_TYPE_RGB_ALPHA : PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                 PNG_FILTER_TYPE_DEFAULT);
    png_text t[2] = {};
    char k1[] = "Comment", v1[] = "from the other computer", k2[] = "Big", v2[] = "squeezed words, squeezed words, squeezed words";
    t[0].compression = PNG_TEXT_COMPRESSION_NONE;
    t[0].key = k1;
    t[0].text = v1;
    t[1].compression = PNG_TEXT_COMPRESSION_zTXt;
    t[1].key = k2;
    t[1].text = v2;
    if (text) png_set_text(png, info, t, 2);
    png_write_info(png, info);
    for (uint32_t y = 0; y < h; ++y) png_write_row(png, const_cast<png_bytep>(px + size_t(y) * w * (alpha ? 4 : 3)));
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    return out;
}

uint32_t crc(const uint8_t *p, size_t n)
{
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}

// Only a PNG's signature and first chunk (its size), then its end
std::vector<uint8_t> headOnly(uint32_t w, uint32_t h)
{
    std::vector<uint8_t> v{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    auto chunk = [&](const char *type, const std::vector<uint8_t> &data) {
        zrd::media::put32(v, uint32_t(data.size()));
        std::vector<uint8_t> body(type, type + 4);
        body.insert(body.end(), data.begin(), data.end());
        v.insert(v.end(), body.begin(), body.end());
        zrd::media::put32(v, crc(body.data(), body.size()));
    };
    std::vector<uint8_t> ihdr;
    zrd::media::put32(ihdr, w);
    zrd::media::put32(ihdr, h);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});
    chunk("IHDR", ihdr);
    chunk("IEND", {});
    return v;
}

bool contains(const std::vector<uint8_t> &v, const char *what)
{
    const size_t n = strlen(what);
    return std::search(v.begin(), v.end(), what, what + n) != v.end();
}
}

class TestRemoteDesktop : public QObject
{
    Q_OBJECT
private slots:
    // Sharp text on any screen (view.h): the twin at the app window's size
    void viewAtTheWindowsSize()
    {
        using zrd::ViewRule;
        using zrd::ViewSize;
        // A Mac's 200% window: its pixels, at 200%
        QCOMPARE(ViewRule::fit({2880, 1640, 2}, false), (ViewSize{2880, 1640, 2}));
        // On a slow line: at 100%, the same in points (the app scales it)
        QCOMPARE(ViewRule::fit({2880, 1640, 2}, true), (ViewSize{1440, 820, 1}));
        // 150% (Windows), odd sides made even
        QCOMPARE(ViewRule::fit({1501, 901, 1.5}, false), (ViewSize{1500, 900, 1.5}));
        // 300%: at 200% (its most), the same points
        QCOMPARE(ViewRule::fit({3000, 2400, 3}, false), (ViewSize{2000, 1600, 2}));
        // 75%: at 100%
        QCOMPARE(ViewRule::fit({1200, 600, 0.75}, false), (ViewSize{1600, 800, 1}));
        // A 5K window at 200%: too many pixels for H.264 5.1, so a smaller scale, the same points
        const ViewSize big = ViewRule::fit({5120, 2880, 2}, false);
        QVERIFY(int64_t(big.width) * big.height <= ViewRule::kMostPixels);
        QVERIFY(big.scale > 1.5 && big.scale < 2);
        QVERIFY(qAbs(big.width / big.scale - 2560) < 2 && qAbs(big.height / big.scale - 1440) < 2);
        // A small window: at least 800 × 600 points, its shape kept (the app scales it down)
        QCOMPARE(ViewRule::fit({400, 300, 1}, false), (ViewSize{800, 600, 1}));
        QCOMPARE(ViewRule::fit({800, 300, 2}, false), (ViewSize{3200, 1200, 2}));
        QCOMPARE(ViewRule::fit({100, 80, 1}, false), (ViewSize{800, 640, 1}));
        // Never more 16 × 16 blocks than level 5.1's 36864, counted as the encoder does
        for (const ViewSize ask : {ViewSize{3000, 3146, 1}, ViewSize{4000, 2358, 1}, ViewSize{4096, 2304, 1}, ViewSize{3999, 2001, 1}}) {
            const ViewSize v = ViewRule::fit(ask, false);
            QVERIFY2(int64_t((v.width + 15) / 16) * ((v.height + 15) / 16) <= ViewRule::kMostBlocks,
                     qPrintable(QStringLiteral("%1x%2").arg(v.width).arg(v.height)));
            QVERIFY(v.width % 2 == 0 && v.height % 2 == 0);
        }
        // A very wide one at 100%: 4096 at most, the shape kept
        const ViewSize wide = ViewRule::fit({8000, 1000, 1}, false);
        QCOMPARE(wide.width, 4096);
        QCOMPARE(wide.height, 512);
    }

    // Several screens: the window shows another twin; its size goes again,
    // for that one, at its turn, the line's speed as it was seen
    // The pointer's spot in the whole desktop (place.h): Wayfire takes a virtual
    // pointer's moves over all of it, whatever screen it was made for
    void pointerOnTheOnlyScreen()
    {
        using zrd::Place;
        using zrd::Spot;
        const std::vector<Place> one{{0, 0, 1440, 900}};
        // The middle of a pixel, in sixteenths of a point: a corner, the other one
        QCOMPARE(zrd::spotOf(one, one[0], 0, 0, 1440, 900).value(), (Spot{8, 8, 1440 * 16, 900 * 16}));
        QCOMPARE(zrd::spotOf(one, one[0], 1439, 899, 1440, 900).value(), (Spot{1439 * 16 + 8, 899 * 16 + 8, 1440 * 16, 900 * 16}));
        // Past the picture's edges: on its edge, never off the screen
        QCOMPARE(zrd::spotOf(one, one[0], -50, 5000, 1440, 900).value(), (Spot{8, 899 * 16 + 8, 1440 * 16, 900 * 16}));
        // A picture of another size than the screen's points (one at 200%): the same place
        QCOMPARE(zrd::spotOf(one, one[0], 1440, 900, 2880, 1800).value(), (Spot{720 * 16 + 4, 450 * 16 + 4, 1440 * 16, 900 * 16}));
        // Nothing to say without sizes
        QVERIFY(!zrd::spotOf(one, one[0], 1, 1, 0, 900));
        QVERIFY(!zrd::spotOf(one, Place{0, 0, 0, 900}, 1, 1, 1440, 900));
    }
    void pointerOnTwoScreensEitherOrder()
    {
        using zrd::Place;
        using zrd::Spot;
        // QEMU's two: 1440 × 900, and 1280 × 800 to its right. A click at 265, 143 in
        // the second one's picture (it went to the first one's 563, 161 before)
        const Place a{0, 0, 1440, 900}, b{1440, 0, 1280, 800};
        const Spot s = zrd::spotOf({a, b}, b, 265, 143, 1280, 800).value();
        QCOMPARE(s, (Spot{(1440 + 265) * 16 + 8, 143 * 16 + 8, 2720 * 16, 900 * 16}));
        // (where the compositor puts it: the desktop's left plus the fraction of its width)
        QCOMPARE(double(s.x) / s.xExtent * 2720, 1705.5);
        QCOMPARE(double(s.y) / s.yExtent * 900, 143.5);
        // The other way round: the second screen left of the first
        const Place b2{0, 0, 1280, 800}, a2{1280, 0, 1440, 900};
        QCOMPARE(zrd::spotOf({b2, a2}, a2, 10, 10, 1440, 900).value(), (Spot{(1280 + 10) * 16 + 8, 10 * 16 + 8, 2720 * 16, 900 * 16}));
        QCOMPARE(zrd::spotOf({b2, a2}, b2, 10, 10, 1280, 800).value(), (Spot{10 * 16 + 8, 10 * 16 + 8, 2720 * 16, 900 * 16}));
        // A screen left of 0 (the desktop starts there): counted from it
        const Place l{-1280, 0, 1280, 800}, r{0, 0, 1440, 900};
        QCOMPARE(zrd::spotOf({l, r}, r, 0, 0, 1440, 900).value(), (Spot{1280 * 16 + 8, 8, 2720 * 16, 900 * 16}));
        // One below another: by y as well
        const Place top{0, 0, 1440, 900}, under{200, 900, 1280, 800};
        QCOMPARE(zrd::spotOf({top, under}, under, 0, 799, 1280, 800).value(), (Spot{200 * 16 + 8, (900 + 799) * 16 + 8, 1480 * 16, 1700 * 16}));
        // Left to right, then top to bottom (the order the app counts them in)
        QVERIFY(zrd::leftOf(b2, a2) && !zrd::leftOf(a2, b2));
        QVERIFY(zrd::leftOf(top, under) && !zrd::leftOf(under, top));
    }
    void pointerOnTheCoveredTwin()
    {
        using zrd::Place;
        using zrd::Spot;
        // The covered screen: the real one (covered) and its twin right of it, the
        // twin at 200% (2880 × 1800 pixels, 1440 × 900 points)
        const Place real{0, 0, 1440, 900}, twin{1440, 0, 1440, 900};
        const Spot first = zrd::spotOf({real, twin}, twin, 0, 0, 2880, 1800).value();
        QCOMPARE(first, (Spot{1440 * 16 + 4, 4, 2880 * 16, 900 * 16}));
        // The last pixel: still on the twin, never on the real screen beside it
        const Spot last = zrd::spotOf({real, twin}, twin, 2879, 1799, 2880, 1800).value();
        QVERIFY(last.x < 2880 * 16 && last.x >= 1440 * 16 && last.y < 900 * 16);
        // Far past the twin's left edge: on the twin's edge, not the cover's screen
        QVERIFY(zrd::spotOf({real, twin}, twin, -5000, 10, 2880, 1800).value().x >= 1440 * 16);
        // Another connection's twin further right, and the screen Wayfire keeps: in the desktop too
        const Place other{2880, 0, 1920, 1080};
        QCOMPARE(zrd::spotOf({real, twin, other}, twin, 100, 100, 2880, 1800).value(), (Spot{(1440 + 50) * 16 + 4, 50 * 16 + 4, 4800 * 16, 1080 * 16}));
    }
    void viewAgainForAnotherTwin()
    {
        zrd::ViewRule r;
        r.rate(3000, 0);
        r.ask(2880, 1640, 2, 0);
        QCOMPARE(*r.due(5000), (zrd::ViewSize{2880, 1640, 2}));
        QVERIFY(!r.due(5200));
        r.again();
        QVERIFY(!r.due(5050));   // (its turn: 100 ms after the last)
        QCOMPARE(*r.due(5200), (zrd::ViewSize{2880, 1640, 2}));
        QVERIFY(!r.due(5400));
        // A slow line stays slow through it (no first wait again, no 2x at once)
        r.rate(1000, 6000);
        QCOMPARE(*r.due(9100), (zrd::ViewSize{1440, 820, 1}));
        r.again();
        QCOMPARE(*r.due(9300), (zrd::ViewSize{1440, 820, 1}));
    }

    void viewFollowsTheLine()
    {
        zrd::ViewRule r;
        QVERIFY(!r.due(0));   // (nothing asked: its own size)
        r.rate(2500, 0);
        r.ask(2880, 1640, 2, 0);
        // The first waits for the line's speed to show (the line's first guess
        // is between), at most 1.5 s
        QVERIFY(!r.due(10));
        QCOMPARE(r.nextAt(10), int64_t(1500));
        r.rate(3000, 300);
        QCOMPARE(*r.due(310), (zrd::ViewSize{2880, 1640, 2}));
        QVERIFY(!r.due(320));   // (the same: nothing new)
        // Dragged bigger: one every 100 ms at most, the last one in the end
        r.ask(3000, 1700, 2, 350);
        QVERIFY(!r.due(350));
        QCOMPARE(r.nextAt(350), int64_t(410));
        r.ask(3100, 1800, 2, 410);
        QCOMPARE(*r.due(410), (zrd::ViewSize{3100, 1800, 2}));
        // Slow for 3 s: at 100%
        r.rate(1500, 1000);
        QVERIFY(!r.due(3000));
        QCOMPARE(*r.due(4000), (zrd::ViewSize{1550, 900, 1}));
        // A moment above isn't enough; 5 s from 2.6 Mbit/s is
        r.rate(2000, 5000);
        r.rate(1500, 5200);
        QVERIFY(!r.due(9000));
        r.rate(3000, 9000);
        QVERIFY(!r.due(13000));
        QCOMPARE(*r.due(14000), (zrd::ViewSize{3100, 1800, 2}));
        // What can't be a window changes nothing
        r.ask(0, 900, 1, 20000);
        r.ask(900, 900, 0, 20000);
        QVERIFY(!r.due(20000));

        // A slow line seen at once: the first already at 100%
        zrd::ViewRule s;
        s.rate(2500, 0);
        s.ask(2880, 1640, 2, 0);
        s.rate(1200, 400);
        QCOMPARE(*s.due(450), (zrd::ViewSize{1440, 820, 1}));
        // and it stays so until fast for 5 s
        s.rate(3000, 1000);
        QVERIFY(!s.due(5000));
        QCOMPARE(*s.due(6000), (zrd::ViewSize{2880, 1640, 2}));

        // Still between after 1.5 s: as asked
        zrd::ViewRule b;
        b.rate(2500, 0);
        b.ask(1800, 1100, 1.5, 100);
        QVERIFY(!b.due(1500));
        QCOMPARE(*b.due(1600), (zrd::ViewSize{1800, 1100, 1.5}));
    }

    void layoutTypes()
    {
        zrd::Keys keys;
        QVERIFY(keys.load("de", "", ""));
        QVERIFY(!keys.keymapText().empty());
        // Shift down and up: the modifiers the virtual keyboard is told
        QVERIFY(keys.press(KEY_LEFTSHIFT, true).depressed != 0);
        QCOMPARE(keys.press(KEY_LEFTSHIFT, false).depressed, uint32_t(0));
        keys.press(KEY_CAPSLOCK, true);
        keys.press(KEY_CAPSLOCK, false);
        QVERIFY(keys.mods().locked != 0);
        keys.reset();
        QCOMPARE(keys.mods().locked, uint32_t(0));
    }

    // For work: the app computer's layout (src/remote/line/src/desk.rs LAYOUT)
    void theAppsLayout()
    {
        zrd::Keys keys;
        QVERIFY(keys.load("us", "", ""));
        QVERIFY(keys.load("fr", "mac", ""));
        QCOMPARE(keys.layout(), std::string("fr"));
        QCOMPARE(keys.variant(), std::string("mac"));
        // The key where Q is on a QWERTY keyboard types A on a French one
        xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
        const std::string text = keys.keymapText();
        xkb_keymap *map = xkb_keymap_new_from_string(ctx, text.c_str(), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
        QVERIFY(map);
        xkb_state *state = xkb_state_new(map);
        QCOMPARE(xkb_state_key_get_one_sym(state, KEY_Q + 8), xkb_keysym_t(XKB_KEY_a));
        xkb_state_unref(state);
        xkb_keymap_unref(map);
        xkb_context_unref(ctx);
        // A layout this computer doesn't have: false, and French stays
        QVERIFY(!keys.load("nosuchlayout", "", ""));
        QCOMPARE(keys.layout(), std::string("fr"));
        // The first one unknown: US, and false
        zrd::Keys other;
        QVERIFY(!other.load("nosuchlayout", "", ""));
        QCOMPARE(other.layout(), std::string("us"));
        QVERIFY(!other.keymapText().empty());
    }

    // A Mac's keypad (the app asks for "numpad:mac" with its layout): digits and
    // the point with Num Lock off, as the Remote keyboard starts; without it, a
    // PC's keypad: Delete, End, nothing
    void macKeypad()
    {
        xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
        const auto sym = [ctx](const zrd::Keys &k, uint32_t evdev) {
            xkb_keymap *map = xkb_keymap_new_from_string(ctx, k.keymapText().c_str(), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            xkb_state *state = map ? xkb_state_new(map) : nullptr;
            const xkb_keysym_t s = state ? xkb_state_key_get_one_sym(state, evdev + 8) : XKB_KEY_NoSymbol;
            if (state) xkb_state_unref(state);
            if (map) xkb_keymap_unref(map);
            return s;
        };
        zrd::Keys keys;
        QVERIFY(keys.load("us", "mac", ""));
        QCOMPARE(sym(keys, KEY_KPDOT), xkb_keysym_t(XKB_KEY_KP_Delete));
        QCOMPARE(sym(keys, KEY_KP1), xkb_keysym_t(XKB_KEY_KP_End));
        QVERIFY(keys.load("us", "mac", "numpad:mac"));
        QCOMPARE(keys.options(), std::string("numpad:mac"));
        QCOMPARE(sym(keys, KEY_KPDOT), xkb_keysym_t(XKB_KEY_KP_Decimal));
        QCOMPARE(sym(keys, KEY_KP1), xkb_keysym_t(XKB_KEY_KP_1));
        QCOMPARE(sym(keys, KEY_KP5), xkb_keysym_t(XKB_KEY_KP_5));
        QCOMPARE(sym(keys, KEY_KP0), xkb_keysym_t(XKB_KEY_KP_0));
        // (the keys around it as ever)
        QCOMPARE(sym(keys, KEY_KPPLUS), xkb_keysym_t(XKB_KEY_KP_Add));
        QCOMPARE(sym(keys, KEY_A), xkb_keysym_t(XKB_KEY_a));
        // A layout it doesn't have: US, with the options still
        zrd::Keys other;
        QVERIFY(!other.load("nosuchlayout", "", "numpad:mac"));
        QCOMPARE(other.layout(), std::string("us"));
        QCOMPARE(sym(other, KEY_KPDOT), xkb_keysym_t(XKB_KEY_KP_Decimal));
        // Back to none: a PC's keypad again
        QVERIFY(keys.load("us", "mac", ""));
        QCOMPARE(keys.options(), std::string());
        QCOMPARE(sym(keys, KEY_KPDOT), xkb_keysym_t(XKB_KEY_KP_Delete));
        xkb_context_unref(ctx);
    }

    void tiles()
    {
        zrd::Tiles t;
        t.reset(200, 130);   // 4 × 3 tiles, the last ones cut short
        t.touch(zrd::Rect{10, 10, 5, 5}, 1000);
        t.sentLossy(zrd::Rect{10, 10, 5, 5});
        QVERIFY(t.anyLossy());
        QVERIFY(t.settled(1100, 200).empty());   // not still long enough
        const auto settled = t.settled(1300, 200);
        QCOMPARE(int(settled.size()), 1);
        QCOMPARE(settled[0].w, 64);
        t.sentLossless(settled[0]);
        QVERIFY(!t.anyLossy());
        // Two rows of the same run join; the last column is cut to the screen
        t.sentLossy(zrd::Rect{150, 0, 50, 130});
        const auto column = t.settled(5000, 200);
        QCOMPARE(int(column.size()), 1);
        QCOMPARE(column[0].x, 128);
        QCOMPARE(column[0].w, 72);
        QCOMPARE(column[0].h, 130);
    }

    void aPieceAFrameMayHaveOvertaken()
    {
        // A piece of four tiles goes at 1000 ms; a frame at 1500 changes its
        // second tile: all four go again (the app may have dropped the piece).
        // Long after (3 s), or a piece of one tile: only what changed
        zrd::Tiles t;
        t.reset(320, 128);   // 5 × 2 tiles
        t.sentLossy(zrd::Rect{0, 0, 320, 128});
        t.sentLossless(zrd::Rect{0, 0, 256, 64}, 1000);
        t.sentLossless(zrd::Rect{256, 0, 64, 64}, 1000);
        t.sentLossless(zrd::Rect{0, 64, 320, 64}, 1000);
        QVERIFY(!t.anyLossy());
        t.stillComing(zrd::Rect{70, 10, 4, 4}, 1500);
        t.sentLossy(zrd::Rect{70, 10, 4, 4});
        int lossy = 0;
        for (int i = 0; i < 5; ++i) lossy += t.lossy[size_t(i)];
        QCOMPARE(lossy, 4);
        QCOMPARE(int(t.lossy[4]), 0);                         // the piece of one beside it
        for (int i = 5; i < 10; ++i) QCOMPARE(int(t.lossy[size_t(i)]), 0);   // the row below
        // once: they are pieces of one now
        t.sentLossless(zrd::Rect{64, 0, 64, 64}, 1600);
        t.stillComing(zrd::Rect{70, 10, 4, 4}, 1700);
        QCOMPARE(int(t.lossy[0]), 1);
        // the row below, long after its piece went
        t.stillComing(zrd::Rect{70, 70, 4, 4}, 4000);
        t.sentLossy(zrd::Rect{70, 70, 4, 4});
        lossy = 0;
        for (int i = 5; i < 10; ++i) lossy += t.lossy[size_t(i)];
        QCOMPARE(lossy, 1);
    }

    void simplify()
    {
        std::vector<zrd::Rect> many;
        for (int i = 0; i < 40; ++i) many.push_back(zrd::Rect{i * 4, 0, 2, 2});
        const auto merged = zrd::simplify(many, 640, 480, 16);
        QCOMPARE(int(merged.size()), 1);   // all in the first row of tiles
        QCOMPARE(merged[0].h, 64);
        const auto few = zrd::simplify({zrd::Rect{-5, -5, 20, 20}, zrd::Rect{700, 0, 10, 10}}, 640, 480);
        QCOMPARE(int(few.size()), 1);      // clipped, and the one off the screen gone
        QCOMPARE(few[0].w, 15);
    }

    void keptFindsWhatChanged()
    {
        // 128 × 64 (two tiles), rows padded as a compositor's buffer may be
        const int w = 128, h = 64, stride = w * 4 + 16;
        std::vector<uint8_t> a(size_t(stride) * h, 0x40), b;
        zrd::Frame f;
        f.width = w;
        f.height = h;
        f.stride = stride;
        f.format = zrd::kBGRX;
        f.data = a.data();
        zrd::Kept kept;
        // Nothing kept yet: all of it
        f.damage = {zrd::Rect{0, 0, 8, 8}};
        QCOMPARE(kept.changed(f).size(), size_t(1));
        // The whole window said to have changed, one pixel did: only its row of its tile
        b = a;
        b[size_t(10) * stride + 70 * 4] = 0x99;
        f.data = b.data();
        f.damage = {zrd::Rect{0, 0, w, h}};
        std::vector<zrd::Rect> c = kept.changed(f);
        QCOMPARE(c.size(), size_t(1));
        QCOMPARE(c[0].x, 64);
        QCOMPARE(c[0].y, 10);
        QCOMPARE(c[0].w, 64);
        QCOMPARE(c[0].h, 1);
        // The same picture again: nothing (it was kept)
        QVERIFY(kept.changed(f).empty());
        // Damage smaller than a tile: no more than it
        b[size_t(20) * stride + 5 * 4] = 0x11;
        b[size_t(30) * stride + 6 * 4] = 0x22;
        f.damage = {zrd::Rect{4, 18, 10, 20}};
        c = kept.changed(f);
        QCOMPARE(c.size(), size_t(1));
        QCOMPARE(c[0].x, 4);
        QCOMPARE(c[0].y, 20);
        QCOMPARE(c[0].w, 10);
        QCOMPARE(c[0].h, 11);
        // The padding past a row's pixels isn't the picture
        b[size_t(40) * stride + w * 4 + 3] = 0x77;
        f.damage = {zrd::Rect{0, 0, w, h}};
        QVERIFY(kept.changed(f).empty());
        // Another size: all of it
        f.width = 64;
        QCOMPARE(kept.changed(f).size(), size_t(1));
    }

    void framing()
    {
        int sv[2];
        QVERIFY(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
        zrd::media::Link a(sv[0]), b(sv[1]);
        std::vector<uint8_t> big(300000, 7);
        a.send(zrd::media::kFrame, big);
        a.send(zrd::media::kCredit, std::vector<uint8_t>{0, 2});
        std::vector<zrd::media::Message> got;
        for (int i = 0; i < 200 && got.size() < 2; ++i) {
            a.flush();
            QVERIFY(b.read(got));
        }
        QCOMPARE(int(got.size()), 2);
        QCOMPARE(got[0].kind, zrd::media::kFrame);
        QCOMPARE(got[0].body.size(), big.size());
        QCOMPARE(zrd::media::get16(got[1].body.data()), uint16_t(2));
        ::close(sv[0]);
        ::close(sv[1]);
    }

    void pngExact()
    {
        // A part of a BGRX picture, read back exactly
        const int w = 37, h = 21;
        std::vector<uint8_t> px(size_t(w) * h * 4);
        for (size_t i = 0; i < px.size(); ++i) px[i] = uint8_t(i * 13 % 251);
        zrd::Frame f;
        f.data = px.data();
        f.width = w;
        f.height = h;
        f.stride = w * 4;
        f.format = zrd::kBGRX;
        std::vector<uint8_t> out;
        const zrd::Rect r{3, 2, 30, 15};
        QVERIFY(zrd::png(f, r, out));
        png_image image;
        memset(&image, 0, sizeof image);
        image.version = PNG_IMAGE_VERSION;
        QVERIFY(png_image_begin_read_from_memory(&image, out.data(), out.size()));
        image.format = PNG_FORMAT_BGRA;
        std::vector<uint8_t> back(PNG_IMAGE_SIZE(image));
        QVERIFY(png_image_finish_read(&image, nullptr, back.data(), 0, nullptr));
        QCOMPARE(int(image.width), r.w);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
                for (int c = 0; c < 3; ++c)
                    QCOMPARE(back[(size_t(y) * r.w + x) * 4 + c], px[(size_t(r.y + y) * w + r.x + x) * 4 + c]);
    }

    // A PNG the app copied: written again from its pixels alone (clippng.h)
    void clipPngMadeAgain()
    {
        // A picture with see-through parts and text chunks of its own (one compressed)
        const uint32_t w = 23, h = 9;
        std::vector<uint8_t> px(size_t(w) * h * 4);
        for (size_t i = 0; i < px.size(); ++i) px[i] = uint8_t(i * 7 % 253);
        const std::vector<uint8_t> in = madePng(px.data(), w, h, true, true);
        QVERIFY(!in.empty());
        QVERIFY(contains(in, "tEXt") && contains(in, "zTXt"));
        std::vector<uint8_t> out;
        QVERIFY(zrd::cleanPng(in.data(), in.size(), out));
        QVERIFY(!contains(out, "tEXt") && !contains(out, "zTXt") && !contains(out, "iTXt"));
        // The same pixels, exactly
        png_image image;
        memset(&image, 0, sizeof image);
        image.version = PNG_IMAGE_VERSION;
        QVERIFY(png_image_begin_read_from_memory(&image, out.data(), out.size()));
        QVERIFY(image.format & PNG_FORMAT_FLAG_ALPHA);
        image.format = PNG_FORMAT_RGBA;
        std::vector<uint8_t> back(PNG_IMAGE_SIZE(image));
        QVERIFY(png_image_finish_read(&image, nullptr, back.data(), 0, nullptr));
        QCOMPARE(image.width, w);
        QCOMPARE(image.height, h);
        QVERIFY(back == px);
        // Without see-through parts: RGB, the same pixels
        std::vector<uint8_t> rgb(size_t(w) * h * 3);
        for (size_t i = 0; i < rgb.size(); ++i) rgb[i] = uint8_t(i * 11 % 241);
        const std::vector<uint8_t> plain = madePng(rgb.data(), w, h, false, false);
        QVERIFY(zrd::cleanPng(plain.data(), plain.size(), out));
        memset(&image, 0, sizeof image);
        image.version = PNG_IMAGE_VERSION;
        QVERIFY(png_image_begin_read_from_memory(&image, out.data(), out.size()));
        QVERIFY(!(image.format & PNG_FORMAT_FLAG_ALPHA));
        image.format = PNG_FORMAT_RGB;
        back.assign(PNG_IMAGE_SIZE(image), 0);
        QVERIFY(png_image_finish_read(&image, nullptr, back.data(), 0, nullptr));
        QVERIFY(back == rgb);
    }

    void clipPngRefused()
    {
        std::vector<uint8_t> out{1, 2, 3};
        // Not a PNG
        const std::string text = "not a picture at all, only words";
        QVERIFY(!zrd::cleanPng(reinterpret_cast<const uint8_t *>(text.data()), text.size(), out));
        QVERIFY(out.empty());
        // Cut short: its pixels never all came
        const uint32_t w = 40, h = 40;
        std::vector<uint8_t> px(size_t(w) * h * 4, 0x55);
        for (size_t i = 0; i < px.size(); i += 5) px[i] = uint8_t(i);
        const std::vector<uint8_t> whole = madePng(px.data(), w, h, true, false);
        QVERIFY(!zrd::cleanPng(whole.data(), whole.size() / 2, out));
        // Bigger than a copy may be, as its first chunk says: never read
        for (const auto &[pw, ph] : {std::pair<uint32_t, uint32_t>{20000, 10}, {10, 20000}, {9000, 9000}}) {
            const std::vector<uint8_t> big = headOnly(pw, ph);
            QVERIFY(!zrd::cleanPng(big.data(), big.size(), out));
        }
        QVERIFY(!zrd::cleanPng(nullptr, 0, out));
    }

    // The printer as it was made (print/queuecheck.h)
    void printerAsMade()
    {
        const std::string uri = "zirah-remote:/1000/0123456789abcdef";
        zrp::QueueSeen q{uri, "authenticated", {"alex"}, 0};
        QVERIFY(zrp::queueChanged(q, uri, "alex") == nullptr);
        auto changed = [&](const zrp::QueueSeen &c) {
            const char *what = zrp::queueChanged(c, uri, "alex");
            return what ? QString::fromLatin1(what) : QString();
        };
        zrp::QueueSeen c = q;
        c.uri = "socket://printer.example:9100";
        QCOMPARE(changed(c), QStringLiteral("device-uri"));
        c = q;
        c.uri = "zirah-remote:/1000/fedcba9876543210";
        QCOMPARE(changed(c), QStringLiteral("device-uri"));
        c = q;
        c.policy = "default";
        QCOMPARE(changed(c), QStringLiteral("printer-op-policy"));
        c.policy.clear();
        QCOMPARE(changed(c), QStringLiteral("printer-op-policy"));
        c = q;
        c.allowed = {};
        QCOMPARE(changed(c), QStringLiteral("requesting-user-name-allowed"));
        c.allowed = {"alex", "sam"};
        QCOMPARE(changed(c), QStringLiteral("requesting-user-name-allowed"));
        c.allowed = {"sam"};
        QCOMPARE(changed(c), QStringLiteral("requesting-user-name-allowed"));
        c.allowed = {"all"};
        QCOMPARE(changed(c), QStringLiteral("requesting-user-name-allowed"));
        c = q;
        c.shared = 1;
        QCOMPARE(changed(c), QStringLiteral("printer-is-shared"));
        c.shared = -1;
        QCOMPARE(changed(c), QStringLiteral("printer-is-shared"));
    }

    // How the printer's helper knows the backend is in the computer's mount
    // namespace without reading PID 1's /proc (../capture/trust.cpp
    // same_mounts): a program started from here sees these very mounts; one
    // in a mount namespace of its own (unshare) doesn't, nor does nobody
    void mountsTellTheNamespace()
    {
        const pid_t self = getpid();
        QVERIFY(zirah_trust::same_mounts(self, self));
        QVERIFY(!zirah_trust::same_mounts(self, 0));
        QVERIFY(!zirah_trust::same_mounts(0, self));
        QVERIFY(!zirah_trust::same_mounts(self, INT_MAX));
        QProcess here, apart;
        here.start(QStringLiteral("sleep"), {QStringLiteral("30")});
        QVERIFY(here.waitForStarted());
        QVERIFY(zirah_trust::same_mounts(self, pid_t(here.processId())));
        apart.start(QStringLiteral("unshare"), {QStringLiteral("--user"), QStringLiteral("--map-root-user"), QStringLiteral("--mount"),
                                                QStringLiteral("sleep"), QStringLiteral("30")});
        const bool started = apart.waitForStarted();
        // (in its own namespace once unshare made it and runs sleep)
        struct stat ours{}, theirs{};
        const std::string link = "/proc/" + std::to_string(apart.processId()) + "/ns/mnt";
        bool own = false;
        for (int i = 0; started && i < 100 && !own; ++i) {
            own = stat("/proc/self/ns/mnt", &ours) == 0 && stat(link.c_str(), &theirs) == 0 && theirs.st_ino != ours.st_ino;
            if (!own) QTest::qWait(50);
        }
        if (own) QVERIFY(!zirah_trust::same_mounts(self, pid_t(apart.processId())));
        here.kill();
        apart.kill();
        here.waitForFinished();
        apart.waitForFinished();
        if (!own) QSKIP("No mount namespace of its own for a program here (unshare refused)");
    }

    // PID 1's root mount is the one line that counts, however big the tables
    // (anyone may mount through the setuid fusermount3: 600 dead FUSE mounts
    // with long names, a space written \040, are more than 4 MiB), wherever
    // the line is, and only exactly that line
    void rootMountInHugeTables()
    {
        const std::string root = "22 1 254:0 / / ro,relatime shared:1 - erofs /dev/mapper/root ro";
        std::string name;
        for (int i = 0; i < 1000; ++i) name += "\\040";
        std::string fuse;
        for (int i = 0; i < 600; ++i) {
            const std::string n = std::to_string(1000 + i);
            fuse += n + " 22 0:" + n + " / /home/dev/m/" + name + n + " rw,nosuid,nodev,relatime shared:" + n + " - fuse." + name + " " + name + n
                  + " rw,user_id=1000,group_id=1000\n";
        }
        QVERIFY(fuse.size() > (size_t(4) << 20));
        const std::string home = "30 22 254:1 / /home rw,relatime shared:2 - ext4 /dev/mapper/home rw\n";

        std::istringstream first(root + "\n" + home + fuse);
        QCOMPARE(QString::fromStdString(zirah_trust::root_mount(first)), QString::fromStdString(root));
        // (the first at "/" is the root; "/home" isn't "/")
        std::istringstream later(home + fuse + root + "\n31 22 0:40 / / rw - tmpfs tmpfs rw\n");
        QCOMPARE(QString::fromStdString(zirah_trust::root_mount(later)), QString::fromStdString(root));
        std::istringstream none(home + fuse);
        QVERIFY(zirah_trust::root_mount(none).empty());

        std::istringstream last(fuse + home + root + "\n");
        QVERIFY(zirah_trust::has_mount(last, root));
        // Another namespace's copy (its own id), the root mount somewhere else, a line not quite it, no line
        std::istringstream copy(fuse + "4127 4126 254:0 / / ro,relatime shared:1 - erofs /dev/mapper/root ro\n");
        QVERIFY(!zirah_trust::has_mount(copy, root));
        std::istringstream chrooted(fuse + "22 1 254:0 / /srv/jail ro,relatime shared:1 - erofs /dev/mapper/root ro\n");
        QVERIFY(!zirah_trust::has_mount(chrooted, root));
        std::istringstream longer(root + " \n");
        QVERIFY(!zirah_trust::has_mount(longer, root));
        std::istringstream any(root + "\n");
        QVERIFY(!zirah_trust::has_mount(any, ""));
    }

    // Mounts made and taken away between the reads change nothing; a remount
    // of "/" (its line changes) means looking again, a little later; a table
    // without PID 1's root mount never passes
    void rootMountThroughChurn()
    {
        const std::string root = "22 1 254:0 / / ro,relatime shared:1 - erofs /dev/mapper/root ro";
        int reads = 0, looks = 0;
        // (each read of either table has other mounts than the one before)
        const auto churned = [](int n, const std::string &line) {
            std::string t;
            for (int i = 0; i < n % 7; ++i) t += std::to_string(500 + n * 10 + i) + " 22 0:9" + std::to_string(i) + " / /media/s" + std::to_string(i) + " rw - vfat /dev/sdb1 rw\n";
            return t + line + "\n" + std::to_string(900 + n) + " 22 0:99 / /run/user/1000/f" + std::to_string(n) + " rw - fuse.x x rw\n";
        };
        const auto ours = [&] {
            std::istringstream t(churned(++reads, root));
            return zirah_trust::root_mount(t);
        };
        const auto theirs = [&](const std::string &line) {
            std::istringstream t(churned(++looks + 3, root));
            return zirah_trust::has_mount(t, line);
        };
        QVERIFY(zirah_trust::same_root_mount(ours, theirs));
        QCOMPARE(reads, 2);
        QCOMPARE(looks, 1);

        // "/" remounted between the first reads: its options, then as they stay
        const std::string rw = "22 1 254:0 / / rw,relatime shared:1 - erofs /dev/mapper/root rw";
        reads = looks = 0;
        const auto remounted = [&] {
            ++reads;
            std::istringstream t(churned(reads, reads < 2 ? root : rw));
            return zirah_trust::root_mount(t);
        };
        const auto theirsNow = [&](const std::string &line) {
            std::istringstream t(churned(++looks, rw));
            return zirah_trust::has_mount(t, line);
        };
        QVERIFY(zirah_trust::same_root_mount(remounted, theirsNow));
        QCOMPARE(looks, 2);

        // Another namespace: five looks, then no
        reads = looks = 0;
        const auto elsewhere = [&](const std::string &line) {
            std::istringstream t(churned(++looks, "4127 4126 254:0 / / ro,relatime shared:1 - erofs /dev/mapper/root ro"));
            return zirah_trust::has_mount(t, line);
        };
        QVERIFY(!zirah_trust::same_root_mount(ours, elsewhere));
        QCOMPARE(looks, 5);
        // Nothing of PID 1's to read: no at once
        looks = 0;
        QVERIFY(!zirah_trust::same_root_mount([] { return std::string(); }, theirs));
        QCOMPARE(looks, 0);
    }

    void h264()
    {
        qputenv("ZIRAH_RD_ENCODER", "x264");
        zrd::H264 enc;
        QVERIFY(enc.open(640, 360, 30, 1500));
        QCOMPARE(QString::fromLatin1(enc.name()), QStringLiteral("x264"));
        std::vector<uint8_t> px(640 * 360 * 4, 0x40), bits;
        QVERIFY(enc.encode(px.data(), 640 * 4, zrd::kBGRX, true, bits));
        // Annex B, starting with a start code and the sequence's parameters
        QVERIFY(bits.size() > 4 && bits[0] == 0 && bits[1] == 0 && (bits[2] == 1 || (bits[2] == 0 && bits[3] == 1)));
        QVERIFY(!enc.setRate(300, 0));   // x264 takes it as it is
        px.assign(px.size(), 0x90);
        QVERIFY(enc.encode(px.data(), 640 * 4, zrd::kBGRX, false, bits));
        QVERIFY(!enc.broken());
        QVERIFY(enc.codec().rfind("avc1.4d00", 0) == 0);
        // A frame's share of its speed (the door's "full"): x264 the line's at once
        QCOMPARE(enc.fps(), 30);
        QCOMPARE(int(enc.frameBytes()), 300 * 1000 / 8 / 30);
        QVERIFY(!enc.behind());
        QVERIFY(!enc.catchUp(10000));
        // x264 at 30 frames a second at most, even asked for the chip's 60
        zrd::H264 sixty;
        QVERIFY(sixty.open(640, 360, 60, 1500));
        QCOMPARE(sixty.fps(), 30);
    }

    // The stream is the screen's own size, not rounded up to whole 16-pixel
    // blocks (1 Jan 2027: 1080 rows went as 1088, and the app squeezed them in,
    // the video up to 8 rows above the exact tiles): decoded, the same size,
    // and a row the screen has is on that row
    void h264IsTheScreensSize()
    {
        qputenv("ZIRAH_RD_ENCODER", "x264");
        const struct { int w, h, row; } sizes[] = {{1920, 1080, 1070}, {3420, 2146, 2140}, {1440, 900, 894}};
        for (const auto &t : sizes) {
            zrd::H264 enc;
            QVERIFY(enc.open(t.w, t.h, 30, 20000));
            // dark grey, and a white band of 4 rows near the bottom
            std::vector<uint8_t> px(size_t(t.w) * size_t(t.h) * 4, 0x30);
            std::memset(px.data() + size_t(t.row) * size_t(t.w) * 4, 0xff, size_t(t.w) * 4 * 4);
            std::vector<uint8_t> bits;
            QVERIFY(enc.encode(px.data(), t.w * 4, zrd::kBGRX, true, bits));
            const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
            QVERIFY(codec);
            AVCodecContext *dec = avcodec_alloc_context3(codec);
            QVERIFY(dec && avcodec_open2(dec, codec, nullptr) == 0);
            AVPacket *pkt = av_packet_alloc();
            AVFrame *frame = av_frame_alloc();
            // (libavcodec reads a little past the end: zeros there)
            const size_t n = bits.size();
            bits.resize(n + AV_INPUT_BUFFER_PADDING_SIZE, 0);
            pkt->data = bits.data();
            pkt->size = int(n);
            QCOMPARE(avcodec_send_packet(dec, pkt), 0);
            avcodec_send_packet(dec, nullptr);   // (the end: out with it)
            QCOMPARE(avcodec_receive_frame(dec, frame), 0);
            QCOMPARE(frame->width, t.w);
            QCOMPARE(frame->height, t.h);
            // (luma: inside the white band bright, a few rows above it dark)
            auto luma = [&](int y) {
                long sum = 0;
                for (int x = 0; x < t.w; ++x) sum += frame->data[0][size_t(y) * size_t(frame->linesize[0]) + size_t(x)];
                return double(sum) / t.w;
            };
            QVERIFY2(luma(t.row + 1) > 200 && luma(t.row + 2) > 200,
                     qPrintable(QStringLiteral("%1x%2 row %3: %4").arg(t.w).arg(t.h).arg(t.row + 1).arg(luma(t.row + 1))));
            QVERIFY(luma(t.row - 6) < 80);
            av_frame_free(&frame);
            av_packet_free(&pkt);
            avcodec_free_context(&dec);
        }
    }

    // Sound (sound.h): 20 ms Opus packets of what plays, nothing while it's silent
    void soundGoesAsOpus()
    {
        zrd::Sound s(99);   // (never read or written in these)
        QVERIFY(s.open());
        std::vector<int16_t> tone(size_t(zrd::Sound::kFrame) * 2 * 5 + 100);
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = int16_t(8000 * std::sin(double(i / 2) * 2 * M_PI * 440 / 48000));
        std::vector<std::vector<uint8_t>> packets;
        s.take(tone.data(), tone.size() / 2, packets);
        QVERIFY2(packets.empty(), "nothing until the line says the app takes it");
        s.setSending(true);
        s.take(tone.data(), tone.size() / 2, packets);
        QCOMPARE(packets.size(), size_t(5));   // (the 50 frames left over wait for more)
        for (const auto &p : packets) QVERIFY(!p.empty() && p.size() < 400);
        // Silence: a little of it goes (the end of a word), then none
        packets.clear();
        std::vector<int16_t> quiet(size_t(zrd::Sound::kFrame) * 2 * 30, 0);
        s.take(quiet.data(), quiet.size() / 2, packets);
        QVERIFY(packets.size() >= 9 && packets.size() <= 11);
        packets.clear();
        s.take(tone.data(), tone.size() / 2, packets);
        QVERIFY(!packets.empty());
        // A slow line: 32 kbit/s, and back
        s.setLineKbps(900);
        QCOMPARE(s.bitrate(), 32000);
        s.setLineKbps(1500);
        QCOMPARE(s.bitrate(), 32000);
        s.setLineKbps(5000);
        QCOMPARE(s.bitrate(), 64000);
    }

    // The app's microphone (sound.h): only while on; a lost packet from its copy
    void theMicrophone()
    {
        int err = 0;
        OpusEncoder *app = opus_encoder_create(48000, 1, OPUS_APPLICATION_VOIP, &err);
        QVERIFY(err == OPUS_OK);
        std::vector<std::vector<uint8_t>> opus;
        for (int f = 0; f < 6; ++f) {
            int16_t pcm[zrd::Sound::kFrame];
            for (int i = 0; i < zrd::Sound::kFrame; ++i) pcm[i] = int16_t(6000 * std::sin(double(f * zrd::Sound::kFrame + i) * 2 * M_PI * 300 / 48000));
            uint8_t out[1275];
            const int n = opus_encode(app, pcm, zrd::Sound::kFrame, out, sizeof out);
            QVERIFY(n > 0);
            opus.emplace_back(out, out + n);
        }
        opus_encoder_destroy(app);
        // A MIC datagram as the app's line makes it (src/remote/line/src/sound.rs)
        auto datagram = [&](uint32_t number, bool twice) {
            const std::vector<uint8_t> &p = opus[number - 1];
            std::vector<uint8_t> d{0x76, uint8_t(twice ? 1 : 0)};
            zrd::media::put16(d, uint16_t(p.size()));
            zrd::media::put32(d, number);
            d.insert(d.end(), p.begin(), p.end());
            if (twice) d.insert(d.end(), opus[number - 2].begin(), opus[number - 2].end());
            return d;
        };
        zrd::Sound s(99);
        std::vector<int16_t> heard;
        s.heard = &heard;
        auto d1 = datagram(1, false);
        s.micDatagram(d1.data(), d1.size());
        QVERIFY2(heard.empty(), "not while it's off");
        s.setMic(true);
        s.micDatagram(d1.data(), d1.size());
        QCOMPARE(heard.size(), size_t(zrd::Sound::kFrame));
        s.micDatagram(d1.data(), d1.size());
        QCOMPARE(heard.size(), size_t(zrd::Sound::kFrame));   // the same again: not used
        // 2 is lost; 3 carries it
        auto d3 = datagram(3, true);
        s.micDatagram(d3.data(), d3.size());
        QCOMPARE(heard.size(), size_t(zrd::Sound::kFrame) * 3);
        // 4 and 5 lost, no copy: Opus makes them up
        auto d6 = datagram(6, false);
        s.micDatagram(d6.data(), d6.size());
        QCOMPARE(heard.size(), size_t(zrd::Sound::kFrame) * 6);
        // Badly made ones are dropped
        for (int cut : {1, 7, 9}) {
            auto bad = datagram(6, true);
            bad.resize(size_t(cut));
            s.micDatagram(bad.data(), bad.size());
        }
        auto bad = datagram(6, false);
        bad[0] = 0x75;
        s.micDatagram(bad.data(), bad.size());
        bad = datagram(6, false);
        bad.push_back(0);   // something after it, without the flag
        s.micDatagram(bad.data(), bad.size());
        QCOMPARE(heard.size(), size_t(zrd::Sound::kFrame) * 6);
        s.setMic(false);
        auto d7 = datagram(6, false);
        d7[7] = 7;
        s.micDatagram(d7.data(), d7.size());
        QCOMPARE(heard.size(), size_t(zrd::Sound::kFrame) * 6);
    }
};

QTEST_GUILESS_MAIN(TestRemoteDesktop)
#include "tst_remotedesktop.moc"
