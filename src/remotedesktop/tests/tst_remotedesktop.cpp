// The keyboard here, which parts of the screen go again exactly, the media
// line's framing, and that H.264 and the PNG tiles come out (make tests APP=remotedesktop)
#include "encoder.h"
#include "keys.h"
#include "media.h"
#include "sound.h"
#include "tilepng.h"
#include "tiles.h"

#include <QTest>
#include <cmath>
#include <cstring>
#include <opus/opus.h>
#include <linux/input-event-codes.h>
#include <png.h>
#include <sys/socket.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

class TestRemoteDesktop : public QObject
{
    Q_OBJECT
private slots:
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
