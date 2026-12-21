#pragma once

// Zirah capture client: reads the screen through the zirah-capture Wayfire
// plugin (protocol zirah-capture-v1.xml). The compositor offers it only to
// Zirah's capture programs, so available() is false everywhere else.
//
//   ZirahCapture::Client capture;           // in the thread that will use it
//   auto shot = capture.captureRegion({0, 0, 800, 600}, ZirahCapture::Cursor);
//   if (shot.ok()) shot.image.save(...);     // else shot.error says why
//
// Each Client has its own Wayland event queue on Qt's connection, so a call
// waits for its own frame without running Qt's event loop, and a Client can
// live in a worker thread (one Client per thread; don't share one).

#include <QImage>
#include <QRect>
#include <QString>
#include <memory>

namespace ZirahCapture {

enum Flag {
    Cursor = 1,   // draw the pointer
    Shadow = 2,   // window captures: keep the frame's shadow (otherwise cut to the frame)
    Stream = 4,   // part of a recording or share: the shell shows it, with setLabel's text
    Clicks = 8,   // with Stream: a fading ring where the pointer was pressed in the last half second
};

struct Shot {
    // Format_ARGB32_Premultiplied, devicePixelRatio = scale. Screen and region
    // shots are opaque; window shots are transparent outside the window.
    QImage image;
    qreal scale = 1;
    // The captured area in global logical coordinates (for a window: where
    // its picture lies; a window on another desktop lies off the screens).
    QRect logical;
    // Empty when it worked; otherwise one of "unavailable" (not offered to
    // this program, or no Wayland), "locked", "gone" (output or window no
    // longer there), "busy", "invalid" (bad area or arguments), "timeout",
    // "connection" (the Wayland connection broke) or "memory".
    QString error;
    bool ok() const { return error.isEmpty() && !image.isNull(); }
};

class Client {
public:
    // Needs a QGuiApplication on the wayland platform. Blocks for a round trip
    // to the compositor. Clients can be made and destroyed freely, on any
    // thread: the screens are bound once per process and kept (see capture.cpp).
    Client();
    ~Client();
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    // False when the compositor doesn't offer the capture global to this
    // program (not on the allowlist) or there is no Wayland connection.
    bool available() const;

    // What the shell's capture light says while this client streams
    // ("Recording", or the app the screen is shared with).
    void setLabel(const QString &label);

    // Each call blocks until the picture is made (about a frame).
    // outputName is QScreen::name() (the wl_output name, e.g. "DP-1").
    Shot captureOutput(const QString &outputName, int flags = 0);
    Shot captureRegion(const QRect &globalLogical, int flags = 0);
    Shot captureView(quint32 viewId, int flags = 0);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

// ---- Starting a capture program ---------------------------------------------
//
// Zirah's capture programs (/usr/bin/zirah-screenshot and
// /usr/libexec/xdg-desktop-portal-zirah) are installed setgid to the group
// zirah-capture (mode 2755). Started that way, the kernel makes them
// non-dumpable from the first instruction: no app can ptrace them or open
// their memory, not even the one that started them. The kernel also
// records the group on each socket they connect while they hold it, and that
// is how the compositor's gate and its IPC socket recognise them (src/capture
// gate.cpp): an app can't get that group into a connection of its own.
//
// startProgram(), first thing in main(), before Qt:
//   - removes the variables that would make the program load code it wasn't
//     built with (glibc already ignores LD_* in a setgid program), and turns
//     off the user-writable caches of compiled code (Mesa's shaders, QML's
//     .qmlc files)
//   - with the group: pins the runtime folder, session bus and PATH to the
//     session's own, connects to the compositor (Wayland, handed to Qt as
//     WAYLAND_SOCKET, and Wayfire's IPC socket, see takeIpcSocket()), then
//     drops the group for good: the rest runs as the person's own group, and
//     nothing the program starts (ffmpeg, Files) inherits it
//   - with the group: also takes Qt's own options out of argv (-platformpluginpath
//     would load any library into the program; whoever starts it chooses argv)
// In a build tree (no group) it only does the first.
void startProgram(int &argc, char **argv);

// ---- Starting a protected desktop program ----------------------------------
//
// The shell (/usr/bin/zirah-shell, setgid zirah-shell) and the lock screen
// (/usr/bin/zirah-lock, setgid zirah-lock) start like a capture program,
// but keep their group as the saved group id for life: that is how services
// tell the real shell's answer to a security question, or the real lock
// screen's unlock, from anyone else's (src/capture/trust.hpp, "Kernel-
// protected desktop programs"). Non-dumpable from exec, nothing can attach
// to them or load code into them; what they start gets its own group back.
// They keep it only when the compositor they reached is the session's own
// (Wayfire, started by the person's active login session, nothing loaded
// into it, and they in its login session): a compositor someone else
// started could click their buttons.
enum class Protected { Shell, Lock };

/** First thing in main(), before Qt: what startProgram() does before it
    connects (code-loading variables and caches, Qt's own options, the
    session's runtime folder, bus and PATH). */
void cleanStart(int &argc, char **argv);

/** Connects to the compositor and keeps the group as the saved group id if
    the compositor is the session's, gives it up otherwise. True if kept. Call
    it in the process that will show the windows, before Qt. */
bool connectProtected(Protected which);

/** Gives the program's group up for good (a shell started only to pass an
    action to the running one, say). */
void giveUpGroup();

/** The IPC connection startProgram() made while it held the group: once, then -1. */
int takeIpcSocket();

/**
 * Whether @pid runs the capture program installed at @path: by the file's
 * inode and the gate's checks when its /proc can be read, otherwise (it isn't
 * dumpable, as an installed capture program never is) by its name and the
 * sign every non-dumpable process shows. The second is only as good as a
 * name: use it to recognise Zirah's programs, not to give anything away.
 */
bool isCaptureProgram(int pid, const QString &path);

/** Why this process shouldn't read the screen (code mapped from outside /usr), or "". */
QString foreignCode();

} // namespace ZirahCapture
