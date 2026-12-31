#pragma once
// One person's look at this screen, for Zirah Remote (src/remote/CONTRACT.md):
// the screen through the compositor's gate as H.264 frames, only as fast as
// the line gives credit for; what has stood still for 0.3 s again exactly
// (PNG tiles), so still text is sharp; keys and the pointer from the app into
// the compositor, when the shell said "see and use".
#include "encoder.h"
#include "keys.h"
#include "media.h"
#include "screen.h"
#include "sound.h"
#include "tiles.h"

#include <QString>

#include <cstdint>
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
    Stream(Screen &screen, H264 &h264, Keys &keys, Control &control, media::Link &link, Sound &sound, media::Link &clip,
           const Options &options);
    int run();   // until it ends: 0, or why not

private:
    void fromLine(const media::Message &m);
    void input(const media::Message &m);   // keys and the pointer, in "see and use"
    void forWork(const media::Message &m); // the layout, text, the power menu (src/remote/line/src/desk.rs)
    void letHeldGo();
    void clipIn(const media::Message &m);      // a copy from the app, to the shell's clipboard
    void fromClip(const media::Message &m);    // the shell: a copy made here, or the app's held
    void micState(bool on, const QString &why);   // to the app, through the line
    void fromShell();
    void want();                       // asks for the next picture when there's credit for it
    void bank(double bytes);           // the tiles' share of the line, less what was sent
    void ready(const Frame &frame);
    void sendFrame(const Frame &frame, const std::vector<Rect> &damage, bool key);
    void sendTiles();
    void resized(int w, int h);
    void stats();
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
    Tiles m_tiles;
    Kept m_kept;   // the picture sent last, to find what really changed
    bool m_going = false, m_using = false, m_ending = false, m_failed = false;
    bool m_key = true, m_refresh = false, m_sharp = true;
    bool m_rekey = false;   // a key frame only because the chip's encoder was made again: the app's picture is still right
    int m_credit = 0;       // frames the door lets go now: one each, never one without
    bool m_heldFrame = false;   // a picture that came with none left (want() sends it when one comes)
    uint32_t m_number = 0;
    int64_t m_lastTiles = 0, m_lastStats = 0, m_lastFrame = 0, m_retryAt = 0;
    int64_t m_nextAt = 0;   // when the frame rate lets the next picture be asked for (0: now)
    int64_t m_askedAt = 0;  // the beat: when the last picture was asked for
    double m_bank = 0;      // bytes the tiles may send now (bank())
    int64_t m_bankAt = 0;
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
