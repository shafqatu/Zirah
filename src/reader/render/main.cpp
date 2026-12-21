// zirah-pdf-render: Zirah's safe PDF reader (/usr/libexec/zirah-pdf-render).
// Zirah Reader and Files never parse a PDF in their own process: they start
// this with a socket as fd 3 and nothing else (src/common/pdfrender/client.h),
// send it a document's bytes and ask for pages, text, annotations, forms and
// changed bytes (server.h lists the requests). Poppler and qpdf run here, in
// a process that seals itself before it reads a byte of the PDF (sandbox.h)
// and that AppArmor confines too (zirah.pdf-render), so a PDF that takes
// it over can't read your files, write anything, use the network or start
// programs. It never opens a user's file itself.
//
//   zirah-pdf-render --serve [--data-mb N] [--test-ops]   what the client runs
//   zirah-pdf-render --check-sandbox [--data-mb N]        seal, try what an attacker
//                                                          would, say what was refused
//
// Its memory limit (RLIMIT_DATA, --data-mb) comes from the client:
// pdfrender::dataLimitMB() in wire.h, 1024 MB plus 6× the document's size
// (and a quarter more for growth). Measured on 3 Dec 2026 (arm64, peak data
// sampled from /proc while zirah-pdf-render-bench --memory ran):
//   - 20-page A4 text PDF (106 KB): 184 MB at most, across a whole page at
//     2600 px (the largest the window asks for before it draws in tiles), a
//     1536 px tile at 400% zoom on a 3× screen, a page at 300 dpi in greys
//     (Make Text Searchable) and redacting all 20 pages at 300 dpi
//   - 40-page PDF of full-page pictures (41 MB): 531 MB. The 400% tile is
//     what costs: Poppler's Splash scales a picture to its whole size on the
//     page before it clips it to the tile, about 225 MB for an A4 page of
//     picture at scale 12 (450 MB for A3); opening, the bytes with changes and
//     a qpdf rotation came to about 3× the document's size
// So the base covers an A3 page of picture at the window's highest zoom with
// room to spare, and 6× the document covers its copies. A PDF that tries to
// use more (a decompression or picture bomb) fails its allocation instead of
// taking the computer's memory.
#include "sandbox.h"
#include "server.h"
#include "warmup.h"
#include "wire.h"

#include <QGuiApplication>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>

namespace
{
int usage()
{
    fprintf(stderr, "usage: zirah-pdf-render --serve [--data-mb N] [--test-ops]\n"
                    "       zirah-pdf-render --check-sandbox [--data-mb N]\n"
                    "Zirah's safe PDF reader: Zirah Reader and Files start it; it talks on fd 3.\n");
    return 2;
}
}

int main(int argc, char **argv)
{
    sandbox::early();
    bool serve = false, check = false, testOps = false;
    qint64 dataMB = pdfrender::dataLimitMB(0);
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--serve")) serve = true;
        else if (!strcmp(argv[i], "--check-sandbox")) check = true;
        else if (!strcmp(argv[i], "--test-ops")) testOps = true;
        else if (!strcmp(argv[i], "--data-mb") && i + 1 < argc) dataMB = qBound(qint64(128), qint64(strtoll(argv[++i], nullptr, 10)), qint64(64 * 1024));
        else return usage();
    }
    if (serve == check) return usage();
    if (serve) {
        struct stat st{};
        if (fstat(3, &st) != 0 || !S_ISSOCK(st.st_mode)) {
            fprintf(stderr, "zirah-pdf-render: fd 3 isn't a socket; it is started by Zirah Reader and Files\n");
            return 2;
        }
    }

    // Qt with no display and nothing from the session: pictures are drawn in
    // memory; no plugins from elsewhere, no platform theme
    qputenv("QT_QPA_PLATFORM", "offscreen");
    for (const char *var : {"QT_QPA_PLATFORMTHEME", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_QPA_GENERIC_PLUGINS",
                            "QT_STYLE_OVERRIDE", "QT_QPA_FONTDIR", "WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS",
                            "XDG_RUNTIME_DIR", "XDG_CURRENT_DESKTOP", "DESKTOP_SESSION"})
        qunsetenv(var);
    int qargc = 1;
    char *qargv[] = {argv[0], nullptr};
    QGuiApplication app(qargc, qargv);
    warmup::warmUp();

    if (check) return sandbox::check(dataMB);
    if (!sandbox::seal(dataMB)) return 3;
    // A request can't be bigger than the memory it would have to fit in
    Server server(3, qMin<qint64>(dataMB << 20, 0xffffffffLL), testOps);
    return server.run();
}
