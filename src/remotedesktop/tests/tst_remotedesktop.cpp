// The keyboard here, which parts of the screen go again exactly, the media
// line's framing, and that H.264 and the PNG tiles come out (make tests APP=remotedesktop)
#include "encoder.h"
#include "keys.h"
#include "media.h"
#include "place.h"
#include "tilepng.h"
#include "tiles.h"
#include "view.h"

#include <QTest>
#include <cstring>
#include <linux/input-event-codes.h>
#include <png.h>
#include <sys/socket.h>
#include <unistd.h>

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
        QVERIFY(enc.codec().rfind("avc1.4d00", 0) == 0);
    }
};

QTEST_GUILESS_MAIN(TestRemoteDesktop)
#include "tst_remotedesktop.moc"
