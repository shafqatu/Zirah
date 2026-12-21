// zirah-audio-scan: Zirah Audio's sealed reader of sound files
// (/usr/libexec/zirah-audio-scan). Zirah Audio never parses a tag or a
// cover picture in its own process: it starts this with the music folders as
// --root, writes file paths to its stdin (one a line) and reads one JSON line
// back for each (reader.h). TagLib, Qt's picture decoders and FFmpeg run here,
// in a process that seals itself before it reads a byte of anyone's music
// (sandbox.h), so a file made to attack them can't read anything outside the
// music folders, write anything, use the network or start programs. The app
// writes the library and the picture cache itself.
//
//   zirah-audio-scan --root DIR… [--data-mb N]               tags, sound and cover art
//   zirah-audio-scan --root DIR… --loudness [--data-mb N]    EBU R128 loudness (loudness.h);
//                                                             an empty line ends an album
//   zirah-audio-scan --check-sandbox --root DIR…             seal, try what an attacker would,
//                                                             say what was refused
#include "loudness.h"
#include "reader.h"
#include "sandbox.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace
{
int usage()
{
    fprintf(stderr, "usage: zirah-audio-scan --root DIR [--root DIR…] [--loudness] [--data-mb N]\n"
                    "       zirah-audio-scan --check-sandbox --root DIR [--data-mb N]\n"
                    "Zirah Audio's sealed reader of sound files: paths on stdin, JSON lines on stdout.\n");
    return 2;
}

void say(const QJsonObject &line)
{
    const QByteArray bytes = QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n';
    if (fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout) != size_t(bytes.size()) || fflush(stdout) != 0) _exit(0);   // the app has gone
}

// One line of stdin, without its newline; false at the end
bool readLine(QByteArray &line)
{
    static char *buf = nullptr;
    static size_t cap = 0;
    const ssize_t n = getline(&buf, &cap, stdin);
    if (n < 0) return false;
    line = QByteArray(buf, int(n));
    while (line.endsWith('\n') || line.endsWith('\r')) line.chop(1);
    return true;
}
}

int main(int argc, char **argv)
{
    sandbox::early();
    bool loudness = false, check = false;
    qint64 dataMB = 1024;
    QByteArrayList roots;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--loudness")) loudness = true;
        else if (!strcmp(argv[i], "--check-sandbox")) check = true;
        else if (!strcmp(argv[i], "--data-mb") && i + 1 < argc) dataMB = qBound(qint64(256), qint64(strtoll(argv[++i], nullptr, 10)), qint64(16 * 1024));
        else if (!strcmp(argv[i], "--root") && i + 1 < argc) {
            // The folder as it really is (Landlock walls the real place, whatever the name)
            char *real = realpath(argv[++i], nullptr);
            if (real) {
                roots << QByteArray(real);
                free(real);
            }
        } else return usage();
    }
    if (roots.isEmpty()) return usage();

    // Qt with nothing from the session: no plugins from elsewhere, no display
    for (const char *var : {"QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_QPA_GENERIC_PLUGINS", "QT_IMAGEIO_MAXALLOC",
                            "WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR"})
        qunsetenv(var);
    int qargc = 1;
    char *qargv[] = {argv[0], nullptr};
    QCoreApplication app(qargc, qargv);
    scan::warmUp();

    if (check) return sandbox::check(dataMB, roots, scan::decodesPicture);
    if (!sandbox::seal(dataMB, roots)) return 3;

    QByteArray line;
    if (loudness) {
        // Songs one a line; an empty line (or the end) closes the album
        scan::AlbumLoudness album;
        bool any = false;
        while (readLine(line)) {
            if (line.isEmpty()) {
                if (any) say(album.finish());
                any = false;
                continue;
            }
            say(album.add(QFile::decodeName(line)));
            any = true;
        }
        if (any) say(album.finish());
        return 0;
    }
    scan::Memo memo;
    while (readLine(line))
        if (!line.isEmpty()) say(scan::readFile(QDir::cleanPath(QFile::decodeName(line)), memo));
    return 0;
}
