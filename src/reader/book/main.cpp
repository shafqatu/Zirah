// zirah-reader-book: Zirah Reader's safe book reader (/usr/libexec/zirah-reader-book).
// Zirah Reader and Files never open an EPUB in their own process: they
// start this with a socket as fd 3 and nothing else (the same client as
// zirah-pdf-render's, src/common/pdfrender/client.h), send it the book's
// bytes and ask for laid-out pages, words, links, chapters, search hits and
// the cover. MuPDF runs here, in a process that seals itself before it reads
// a byte of the book (sandbox.h) and that AppArmor confines too
// (zirah.reader-book), so a book that takes it over can't read your files,
// write anything, use the network or start programs. It never opens a
// person's file itself, never runs a book's scripts and never fetches
// anything a book names (fonts, pictures, audio on the web).
//
// MuPDF is AGPL-3.0; it is linked here and nowhere else (docs/design.md,
// "Zirah Reader", says what that means for Zirah).
//
//   zirah-reader-book --serve [--data-mb N] [--test-ops]   what the client runs
//   zirah-reader-book --check-sandbox [--data-mb N]        seal, try what an attacker
//                                                           would, say what was refused
//
// Its memory limit (RLIMIT_DATA, --data-mb) comes from the client: the same
// rule as the PDF reader's (pdfrender::dataLimitMB, 1024 MB plus 6× the
// book), which leaves MuPDF room for a laid-out chapter's pictures.
#include "bookdoc.h"
#include "sandbox.h"
#include "server.h"
#include "wire.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>

namespace
{
int usage()
{
    fprintf(stderr, "usage: zirah-reader-book --serve [--data-mb N] [--test-ops]\n"
                    "       zirah-reader-book --check-sandbox [--data-mb N]\n"
                    "Zirah Reader's safe book reader: Zirah Reader and Files start it; it talks on fd 3.\n");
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
            fprintf(stderr, "zirah-reader-book: fd 3 isn't a socket; it is started by Zirah Reader and Files\n");
            return 2;
        }
    }
    // Nothing from the session: MuPDF needs no display, no Qt plugins
    for (const char *var : {"WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR", "QT_PLUGIN_PATH"}) unsetenv(var);

    BookDoc doc;
    if (!doc.warmUp()) {
        fprintf(stderr, "zirah-reader-book: MuPDF couldn't lay out its own small book\n");
        return 3;
    }
    if (check) return sandbox::check(dataMB, &doc);
    if (!sandbox::seal(dataMB)) return 3;
    Server server(3, qMin<qint64>(dataMB << 20, 0xffffffffLL), testOps, &doc);
    return server.run();
}
