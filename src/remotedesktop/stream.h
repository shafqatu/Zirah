#pragma once
// One person's look at this computer's screens, for Zirah Remote
// (src/remote/CONTRACT.md): each screen they look at through the compositor's
// gate as H.264 frames, only as fast as the line gives credit for; what has
// stood still for 0.3 s again exactly (PNG tiles), so still text is sharp;
// keys and the pointer from the app into the compositor, when the shell said
// "see and use".
//
// A feed is one of the app's windows: feed 0 its own, which shows one screen
// at a time ("1 of 2" in its bar: only the screen it shows is sent); in full
// screen on a computer with more screens, one more feed for each other one
// there (CONTRACT.md "Several screens"). Each feed has its own encoder and
// tiles; the line's credit and speed are shared.
#include "encoder.h"
#include "keys.h"
#include "media.h"
#include "screen.h"
#include "sound.h"
#include "tiles.h"
#include "view.h"

#include <QString>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace zrd
{
class Control;

struct Options
{
    bool mayUse = false;   // the shell's word (--can use): without it no keyboard or pointer, whatever the line says
    int fps = 30;
};

class Stream
{
public:
    // At most this many feeds (an encoder each)
    static constexpr int kMostFeeds = 4;
    // At most one SHOW this often (each may make or drop encoders): the last one asked meanwhile then
    static constexpr int64_t kShowGapMs = 250;

    Stream(Screen &screen, H264 &h264, Keys &keys, Control &control, media::Link &link, Sound &sound, media::Link &clip,
           const Options &options);
    int run();   // until it ends: 0, or why not

private:
    struct Feed
    {
        int index = 0;
        std::string screen;           // the screen it shows (Screen's name for it)
        H264 *h264 = nullptr;         // feed 0's is the one main() opened before the walls
        std::unique_ptr<H264> own;
        Tiles tiles;
        Kept kept;                    // the picture sent last, to find what really changed
        ViewRule view;
        bool key = true, refresh = false, failed = false;
        bool rekey = false;           // a key frame only because the chip's encoder was made again: the app's picture is still right
        bool told = false;            // the app was told this screen's size (SCREEN), since it showed it
        bool held = false;            // a picture that came with no credit left (want() sends it when one comes)
        bool fresh = false;           // the latest picture is of this screen
        uint32_t number = 0;
        int kbps = 0;                 // its share of the line
        int64_t lastTiles = 0, retryAt = 0, lastFrame = 0;
        int64_t encoderAt = 0;        // when an encoder was last made because none was open or one failed (once a second at most)
        int encoderFails = 0;         // how often one failed (the journal says the first few)
        int64_t nextAt = 0;           // when the frame rate lets the next picture be asked for (0: now)
        int64_t askedAt = 0;          // the beat: when the last picture was asked for
        double bank = 0;              // bytes its tiles may send now (bank())
        int64_t bankAt = 0;
        double moving = 0;            // its frames' bytes lately, halving every quarter of a second (bank())
        int64_t movingAt = 0;
        // What the app was told of the pointer over this window (pointers())
        std::string pointerScreen;    // the screen it was told of
        uint32_t pointerNumber = 0;   // PointerLook's number then
        bool pointerTold = false, elsewhere = false;
        int elsewhereX = -1, elsewhereY = -1;
    };

    void fromLine(const media::Message &m);
    void input(const media::Message &m);   // keys and the pointer, in "see and use"
    void forWork(const media::Message &m); // the layout, text, the power menu (src/remote/line/src/desk.rs)
    void letHeldGo();
    void clipIn(const media::Message &m);      // a copy from the app, to the shell's clipboard
    void fromClip(const media::Message &m);    // the shell: a copy made here, or the app's held
    void micState(bool on, const QString &why);   // to the app, through the line
    void fromShell();
    void want();                       // asks for the next pictures when there's credit for them
    void want(Feed &f);
    void bank(Feed &f, double bytes, bool frame = false);  // the tiles' share of the line, less what was sent (frame: a frame's)
    void ready(Feed &f, const Frame &frame);
    void sendFrame(Feed &f, const Frame &frame, const std::vector<Rect> &damage, bool key);
    void sendTiles(Feed &f);
    void resized(Feed &f, int w, int h);
    void view();                       // the twins at the app windows' sizes (view.h), through the shell
    void show(const std::vector<uint8_t> &body);   // kShow
    void showDue();                    // the SHOW waiting, once its turn comes
    void look(Feed &f, const std::string &screen); // the feed shows that screen from now on
    void screensChanged();             // one came or went, or has another size
    void tell();                       // kScreens to the app, "showing" to the shell
    void share();                      // the line's speed, shared out
    Feed *feed(int index);
    void send(Feed &f, uint8_t kind0, uint8_t kindN, const std::vector<uint8_t> &body);
    void stats();
    void pointers();                   // the pointer over each window, to an app that shows it (kPointerLook)
    void pointerLook(Feed &f, uint8_t what, const std::vector<uint8_t> &rest = {});
    void end(const char *why);

    Screen &m_screen;
    H264 &m_h264;
    Keys &m_keys;
    Control &m_control;
    media::Link &m_link;
    Sound &m_sound;
    bool m_soundGone = false;   // (the helper ended: its socket isn't looked at again)
    // The clipboard (fd 6, see and use; -1 without): copies to and from the
    // shell, which holds this computer's clipboard
    media::Link &m_clip;
    bool m_clipGone = false;
    bool m_clipHold = false;   // text from the control stream: what came after it waits until the clipboard has it
    Options m_options;
    std::vector<std::unique_ptr<Feed>> m_feeds;   // by index (none: no window for it now)
    bool m_going = false, m_using = false, m_ending = false;
    // The app shows the pointer as its own (GO's second byte, in see and use):
    // the pictures then go without it, where the compositor says its shape
    // (m_shapes); where it can't, they have it and the app shows none
    bool m_pointerApp = false, m_shapes = false;
    bool m_sharp = true;
    int m_credit = 0;       // frames the door lets go now: one each, never one without
    int m_kbps = 2500;      // the line's speed
    size_t m_turn = 0;      // the feed that asks first next time (round about: one busy screen can't starve another)
    int64_t m_nextAt = 0;   // when one of them may ask (0: now, or nothing waits)
    std::vector<uint8_t> m_showWanted;   // the last SHOW, until its turn
    bool m_showPending = false;
    int64_t m_showAt = 0;   // when the next SHOW may be done
    int64_t m_lastStats = 0;
    int m_frames = 0;
    uint64_t m_bytes = 0, m_tileBytes = 0;
    double m_encodeMs = 0;
    std::string m_why;
    // After text for the shell to type, keys and the pointer wait until it has
    // (or 250 ms), so Enter after a word goes after the word
    int64_t m_holdUntil = 0;
    std::vector<media::Message> m_held;
    int m_textNo = 0;   // (the shell's "typed" says which text it typed)
    // The compositor keeps this keyboard's modifiers itself (Zirah's input
    // plugin does, for an app on a Mac: ⌘ as on a Mac, src/input-plugin)
    bool m_compositorKeys = false;
};
}
