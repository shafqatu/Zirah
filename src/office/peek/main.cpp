// zirah-office-peek: Zirah's sealed reader of office files
// (/usr/libexec/zirah-office-peek). Files' pictures and Quick Look's words,
// Zirah Office's first pages and its safe viewer all come from here, so
// nothing else in Zirah parses a Word, Excel, PowerPoint or OpenDocument
// file, and the editor (LibreOffice) isn't needed to look at one. The file
// comes on stdin; the process seals itself before it reads a byte of it
// (sandbox.h): no files but the system's, no writing, no network, no
// programs. The words are drawn by Zirah (draw.h), not by the editor.
//
//   zirah-office-peek facts      [--name N]                 a JSON line
//   zirah-office-peek pages      [--name N] [--width PX] [--pages N]
//   zirah-office-peek thumbnail  [--name N] [--edge PX]
//   zirah-office-peek words      [--name N]                 all its words and cells, a JSON line
//   zirah-office-peek strip      [--name N]                 the copy without macros
//   zirah-office-peek --check-sandbox                       seal, try what an attacker would
//
// Out on stdout: one JSON line (model.h's facts, plus "pages", the number
// drawn), then for pages and thumbnail "PNG <length>\n" and each picture,
// for strip "FILE <length>\n" and the copy. --name only helps tell the
// kind; the bytes decide.
#include "draw.h"
#include "model.h"
#include "sandbox.h"
#include "strip.h"

#include <QBuffer>
#include <QFont>
#include <QGuiApplication>
#include <QImageWriter>
#include <QJsonDocument>
#include <QPainter>

#include <archive.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace
{
constexpr qint64 kInputCap = qint64(300) << 20;
constexpr qint64 kDataMB = 1536;

int usage()
{
    fprintf(stderr, "usage: zirah-office-peek facts|words|pages|thumbnail|strip [--name NAME] [--width PX] [--pages N] [--edge PX] < FILE\n"
                    "       zirah-office-peek --check-sandbox\n");
    return 2;
}

void out(const QByteArray &bytes)
{
    if (fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout) != size_t(bytes.size())) _exit(0);   // the reader has gone
}

QByteArray png(const QImage &image)
{
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    QImageWriter w(&buf, "PNG");
    w.setQuality(50);   // zlib level 4: fast (Qt 6.8 takes 0–100 here; see docs/design.md's PNG note)
    w.write(image);
    return bytes;
}

QByteArray readAll(int fd)
{
    QByteArray in;
    char buf[256 * 1024];
    for (ssize_t n; (n = read(fd, buf, sizeof buf)) > 0;) {
        in.append(buf, n);
        if (in.size() > kInputCap) return {};
    }
    return in;
}

// Before sealing: fonts found, the picture plugins and the PNG writer loaded,
// libarchive's zip reader ready
void warmUp()
{
    office::Doc d;
    d.ok = true;
    d.kind = QStringLiteral("document");
    d.font = QStringLiteral("Carlito");
    office::Block b;
    b.kind = office::Block::Heading;
    b.runs << office::Run{QStringLiteral("Zirah"), true, false, false, {}};
    d.blocks << b;
    for (const char *f : {"Caladea", "Liberation Sans", "Liberation Serif"}) {
        office::Block p;
        p.runs << office::Run{QString::fromLatin1(f), false, true, false, {}};
        QFont font{QString::fromLatin1(f)};
        Q_UNUSED(font);
        d.blocks << p;
    }
    const QImage page = office::drawPages(d, 200, 1).value(0);
    png(page);
    for (const char *kind : {"JPEG", "PNG", "GIF", "BMP"}) {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        QImage(4, 4, QImage::Format_RGB32).save(&buf, kind);
        QImage back;
        back.loadFromData(bytes, kind);
    }
    archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    archive_read_free(a);
}

bool works()
{
    office::Doc d;
    d.ok = true;
    d.kind = QStringLiteral("document");
    d.font = QStringLiteral("Carlito");
    office::Block b;
    b.runs << office::Run{QStringLiteral("Harbour Festival 2027"), true, false, false, {}};
    d.blocks << b;
    const QImage page = office::drawPages(d, 300, 1).value(0);
    return !page.isNull() && !png(page).isEmpty();
}
}

int main(int argc, char **argv)
{
    sandbox::early();
    alarm(60);   // a backstop: the caller gives up sooner
    if (argc < 2) return usage();
    const QByteArray mode = argv[1];
    const bool check = mode == "--check-sandbox";
    if (!check && mode != "facts" && mode != "pages" && mode != "thumbnail" && mode != "strip" && mode != "words") return usage();
    QString name;
    int width = 900, pages = 30, edge = 256;
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--name") && i + 1 < argc) name = QString::fromUtf8(argv[++i]);
        else if (!strcmp(argv[i], "--width") && i + 1 < argc) width = qBound(64, atoi(argv[++i]), 2400);
        else if (!strcmp(argv[i], "--pages") && i + 1 < argc) pages = qBound(1, atoi(argv[++i]), 200);
        else if (!strcmp(argv[i], "--edge") && i + 1 < argc) edge = qBound(32, atoi(argv[++i]), 1600);
        else return usage();
    }

    // Qt with nothing from the session: no plugins from elsewhere, no display,
    // no glib loop (it would start threads)
    for (const char *var : {"QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_QPA_GENERIC_PLUGINS", "QT_QPA_PLATFORMTHEME", "QT_STYLE_OVERRIDE",
                            "QT_IMAGEIO_MAXALLOC", "WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR", "QT_QPA_FONTDIR"})
        qunsetenv(var);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_NO_GLIB", "1");
    int qargc = 1;
    char *qargv[] = {argv[0], nullptr};
    QGuiApplication app(qargc, qargv);
    warmUp();
    const QByteArrayList roots{"/etc/fonts", "/var/cache/fontconfig"};
    if (check) return sandbox::check(kDataMB, roots, works);
    if (!sandbox::seal(kDataMB, roots)) return 3;

    const QByteArray bytes = readAll(STDIN_FILENO);
    if (mode == "words") office::readMore();
    const office::Doc doc = office::read(bytes, name);
    QJsonObject facts = office::facts(doc);
    if (mode == "facts") {
        facts["pages"] = office::pageCount(doc);
        out(QJsonDocument(facts).toJson(QJsonDocument::Compact) + '\n');
    } else if (mode == "words") {
        out(QJsonDocument(office::words(doc)).toJson(QJsonDocument::Compact) + '\n');
    } else if (mode == "pages") {
        const QList<QImage> drawn = office::drawPages(doc, width, pages);
        facts["pages"] = int(drawn.size());
        facts["pageCount"] = office::pageCount(doc);
        out(QJsonDocument(facts).toJson(QJsonDocument::Compact) + '\n');
        for (const QImage &img : drawn) {
            const QByteArray p = png(img);
            out("PNG " + QByteArray::number(p.size()) + '\n');
            out(p);
        }
    } else if (mode == "thumbnail") {
        const QImage img = office::thumbnail(doc, edge);
        facts["pages"] = img.isNull() ? 0 : 1;
        out(QJsonDocument(facts).toJson(QJsonDocument::Compact) + '\n');
        if (!img.isNull()) {
            const QByteArray p = png(img);
            out("PNG " + QByteArray::number(p.size()) + '\n');
            out(p);
        }
    } else if (mode == "strip") {
        QString format;
        const QByteArray copy = office::stripMacros(bytes, doc, &format);
        facts["stripped"] = !copy.isEmpty();
        facts["copyFormat"] = format;
        out(QJsonDocument(facts).toJson(QJsonDocument::Compact) + '\n');
        if (!copy.isEmpty()) {
            out("FILE " + QByteArray::number(copy.size()) + '\n');
            out(copy);
        }
    }
    fflush(stdout);
    return doc.ok ? 0 : 1;
}
