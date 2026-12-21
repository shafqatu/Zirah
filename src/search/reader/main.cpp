// zirah-search-read: the search service's sealed reader of files
// (/usr/libexec/zirah-search-read). The search service (zirah-search)
// never parses a document, a photo or a song in its own process: it starts
// this with the person's home as --root, writes one request a line to its
// stdin and reads one JSON line back for each (extract.h). Poppler,
// libarchive, Exiv2, TagLib, Qt's picture decoders and Tesseract run here, in
// a process that seals itself before it reads a byte of anyone's files
// (sandbox.h), so a file made to attack them can't read anything outside the
// home folder, write anything, use the network or start programs.
//
//   zirah-search-read --root DIR… [--data-mb N]          requests on stdin
//   zirah-search-read --check-sandbox --root DIR…        seal, try what an attacker
//                                                         would, say what was refused
#include "extract.h"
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
    fprintf(stderr, "usage: zirah-search-read --root DIR [--root DIR…] [--data-mb N]\n"
                    "       zirah-search-read --check-sandbox --root DIR [--data-mb N]\n"
                    "The search service's sealed reader: \"KIND<tab>FLAGS<tab>PATH\" lines on stdin, JSON lines on stdout.\n");
    return 2;
}

void say(const QJsonObject &line)
{
    const QByteArray bytes = QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n';
    if (fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout) != size_t(bytes.size()) || fflush(stdout) != 0) _exit(0);   // the service has gone
}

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
    bool check = false;
    qint64 dataMB = 1024;
    QByteArrayList roots;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--check-sandbox")) check = true;
        else if (!strcmp(argv[i], "--data-mb") && i + 1 < argc) dataMB = qBound(qint64(256), qint64(strtoll(argv[++i], nullptr, 10)), qint64(8 * 1024));
        else if (!strcmp(argv[i], "--root") && i + 1 < argc) {
            char *real = realpath(argv[++i], nullptr);   // Landlock walls the real place, whatever the name
            if (real) {
                roots << QByteArray(real);
                free(real);
            }
        } else return usage();
    }
    if (roots.isEmpty()) return usage();

    // Qt with nothing from the session: no plugins from elsewhere, no display
    for (const char *var : {"QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_QPA_GENERIC_PLUGINS", "QT_IMAGEIO_MAXALLOC",
                            "WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR", "TESSDATA_PREFIX"})
        qunsetenv(var);
    // Tesseract uses one thread (OpenMP would start its own before sealing)
    qputenv("OMP_THREAD_LIMIT", "1");
    int qargc = 1;
    char *qargv[] = {argv[0], nullptr};
    QCoreApplication app(qargc, qargv);
    extract::warmUp();

    if (check) return sandbox::check(dataMB, roots, extract::decodesPicture);
    if (!sandbox::seal(dataMB, roots)) return 3;

    QByteArray line;
    while (readLine(line)) {
        const QList<QByteArray> f = line.split('\t');
        if (f.size() < 3) {
            say({{"ok", false}, {"error", "bad request"}});
            continue;
        }
        // (a path with tabs in it: the rest of the line)
        const QString path = QDir::cleanPath(QFile::decodeName(line.mid(f[0].size() + f[1].size() + 2)));
        say(extract::read(QString::fromLatin1(f[0]), QString::fromLatin1(f[1]), path));
    }
    return 0;
}
