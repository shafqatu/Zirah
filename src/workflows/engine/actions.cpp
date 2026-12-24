// What each box does. Pictures go through Zirah Pictures' engine (reading
// every kind it reads, saving with the camera details carried over); PDFs are
// only ever opened by Zirah's safe PDF reader (zirah-pdf-render), never here.
// Text tools are in actions_text.cpp; the boxes that ask other parts of
// Zirah (Ask me, apps, the computer, Lockers, the professor, the web) in
// actions_more.cpp.
#include "actions.h"

#include "catalog.h"
#include "client.h"      // src/common/pdfrender
#include "imagesave.h"   // src/pictures
#include "meta.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QImageWriter>
#include <QtMath>
#include <QCborArray>
#include <QCborMap>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTransform>
#include <archive.h>
#include <archive_entry.h>
#include <cerrno>
#include <cmath>
#include <numeric>

namespace wf
{
namespace act
{
QString tr(const char *text) { return QCoreApplication::translate("workflows", text); }

QString shortPath(const QString &p) { return wf::placeWords(p); }

QString fileName(const QString &path) { return QFileInfo(path).fileName(); }

ActionOutcome fail(const QString &why, const QString &code)
{
    ActionOutcome o;
    o.error = why;
    o.code = code;
    return o;
}

Item madeFrom(const Item &from, const QString &path, bool original)
{
    Item i = from;
    i.path = path;
    i.original = original;
    i.text.clear();
    i.hasText = false;
    return i;
}

Item textFrom(const Item &from, const QString &text)
{
    Item i = from;
    i.path.clear();
    i.original = false;
    i.text = text;
    i.hasText = true;
    if (i.stem.isEmpty()) i.stem = tr("Text");
    return i;
}

// A folder setting that can't be used, in plain words: a drive that isn't
// there ("unplugged"), or a place that isn't yours to write
QString folderProblem(const QString &dir, QString *code)
{
    // Under /media or /run/media, the drive's own folder must be there
    static const QRegularExpression media(QStringLiteral("^(/run)?/media/[^/]+/([^/]+)"));
    const auto m = media.match(dir);
    if (m.hasMatch() && !QFileInfo::exists(m.captured(0))) {
        *code = QStringLiteral("unplugged");
        const QString rest = shortPath(dir).section(QStringLiteral(" › "), 1);
        return rest.isEmpty() ? tr("%1 isn’t plugged in").arg(m.captured(2)) : tr("%1 is on %2, which isn’t plugged in").arg(rest, m.captured(2));
    }
    if (!QDir().mkpath(dir)) {
        *code = QStringLiteral("denied");
        return tr("Zirah can’t make the folder %1").arg(shortPath(dir));
    }
    if (!QFileInfo(dir).isWritable()) {
        *code = QStringLiteral("denied");
        return tr("%1 isn’t yours to write in").arg(shortPath(dir));
    }
    return {};
}

// Where a file called `name` goes in `dir`, by the "if a file has that name"
// setting: "" to leave it out (skip)
QString placeIn(const QString &dir, const QString &name, const QString &taken)
{
    const QString first = dir + u'/' + name;
    if (!QFileInfo::exists(first) || taken == QLatin1String("replace")) return first;
    if (taken == QLatin1String("skip")) return {};
    const QFileInfo fi(name);
    const QString base = fi.completeBaseName(), suffix = fi.suffix().isEmpty() ? QString() : u'.' + fi.suffix();
    for (int i = 2; i < 100000; ++i) {
        const QString p = dir + u'/' + base + u' ' + QString::number(i) + suffix;
        if (!QFileInfo::exists(p)) return p;
    }
    return {};
}

ActionOutcome ask(ActionContext &ctx, const QString &what, const QJsonObject &args, QJsonObject *answer)
{
    if (!ctx.session) return fail(tr("This part of Zirah isn’t there to ask"), QStringLiteral("missing"));
    const QJsonObject a = ctx.session->call(what, args);
    if (answer) *answer = a;
    if (a.value("ok").toBool()) return {};
    const QString code = a.value("code").toString(QStringLiteral("failed"));
    QString why = a.value("why").toString();
    if (why.isEmpty()) {
        why = code == QLatin1String("nobody") ? tr("Nobody is at the computer to answer")
            : code == QLatin1String("missing") ? tr("This part of Zirah isn’t there to ask")
            : code == QLatin1String("refused") ? tr("It was refused") : tr("It didn’t work");
    }
    return fail(why, code);
}
} // namespace act

bool boxWide(const QString &code)
{
    static const QStringList box{"unplugged", "noroom", "denied", "refused", "stopped", "nobody", "missing"};
    return box.contains(code);
}

namespace
{
using act::fail;
using act::fileName;
using act::madeFrom;
using act::shortPath;
using act::textFrom;
using act::tr;
using act::folderProblem;
using act::placeIn;

QString suffixOf(const QString &path) { const QString s = QFileInfo(path).suffix(); return s.isEmpty() ? QString() : u'.' + s; }

bool copyOrMove(const QString &from, const QString &to, bool move, QString *error)
{
    if (QFileInfo::exists(to)) QFile::remove(to);
    if (move && QFile::rename(from, to)) return true;   // same drive
    QFile src(from);
    if (!src.copy(to)) { *error = src.errorString(); return false; }
    if (move && !QFile::remove(from)) { *error = tr("the copy is made but the file couldn’t be taken from where it was"); return false; }
    return true;
}

bool stopped(const ActionContext &ctx) { return ctx.cancelled && ctx.cancelled(); }

// An item's text written as a file in the box's folder (for Copy, Save, .zip of text)
QString textAsFile(ActionContext &ctx, const Item &it, const QString &stem)
{
    QDir().mkpath(ctx.dir);
    QString to = ctx.dir + u'/' + stem + QStringLiteral(".txt");
    for (int i = 2; QFileInfo::exists(to); ++i) to = ctx.dir + u'/' + stem + u' ' + QString::number(i) + QStringLiteral(".txt");
    QSaveFile f(to);
    if (!f.open(QIODevice::WriteOnly) || f.write(it.text.toUtf8()) < 0 || !f.commit()) return {};
    return to;
}

// ---- Files ------------------------------------------------------------------------------------

ActionOutcome filesPlace(ActionContext &ctx, const QList<Item> &items, const QString &kind)
{
    // copy | move | save: into a folder (details fill in), with a name pattern
    // (save), as a file of yours. Text is saved as a text file.
    ActionOutcome o;
    const QString pattern = kind == QLatin1String("save") ? ctx.set.value("pattern").toString() : QStringLiteral("{name}");
    const QString taken = ctx.set.value("taken").toString();
    for (int k = 0; k < items.size(); ++k) {
        const Item &it = items.at(k);
        if (stopped(ctx)) return fail(tr("Stopped"), QStringLiteral("stopped"));
        const int n = ctx.first + k + 1, total = qMax(ctx.total, int(items.size()));
        if (it.isGo()) { o.yes.append(it); continue; }
        const QString dir = folderPathFor(ctx.set.value("folder").toString(), it, n, total);
        if (!ctx.tryOnly) {
            QString code;
            const QString problem = folderProblem(dir, &code);
            if (!problem.isEmpty()) return fail(problem, code);
        }
        const QString suffix = it.isFile() ? suffixOf(it.path) : QStringLiteral(".txt");
        const QString name = patternNameFor(pattern, it, n, total) + suffix;
        const QString label = it.isFile() ? fileName(it.path) : itemLabel(it);
        if (ctx.tryOnly) {
            const QString to = dir + u'/' + name;
            ctx.result->notes.append(kind == QLatin1String("move") ? tr("%1 would be moved to %2").arg(label, shortPath(to)) : tr("%1 would be saved as %2").arg(label, shortPath(to)));
            if (ctx.result->samples.isEmpty()) ctx.result->samples.append(QVariantMap{{"saveAs", shortPath(to)}, {"name", name}, {"folder", shortPath(dir)}});
            ctx.log = shortPath(to);
            o.yes.append(it);
            continue;
        }
        const QString to = placeIn(dir, name, taken);
        if (to.isEmpty()) { ctx.result->notes.append(tr("%1 was left out: a file has that name").arg(name)); ctx.log = tr("Left out: a file has that name"); continue; }
        QString from = it.path;
        bool fromOurs = !it.original;
        if (!it.isFile()) {
            from = textAsFile(ctx, it, QFileInfo(name).completeBaseName());
            if (from.isEmpty()) return fail(tr("The text couldn’t be written (is the disk full?)"), QStringLiteral("noroom"));
            fromOurs = true;
        }
        if (QFileInfo(to) == QFileInfo(from)) { o.yes.append(madeFrom(it, to, true)); continue; }
        // Copy keeps yours where it is; Move and Save move what a box made (and Move yours)
        const bool move = kind == QLatin1String("move") || fromOurs;
        QString err;
        if (!copyOrMove(from, to, move, &err)) {
            QStorageInfo st(dir);
            if (st.isValid() && st.bytesAvailable() < QFileInfo(from).size())
                return fail(tr("There isn’t room for %1 on %2").arg(label, st.displayName()), QStringLiteral("noroom"));
            return fail(tr("%1 couldn’t go into %2: %3").arg(label, shortPath(dir), err));
        }
        ctx.log = shortPath(to);
        Item made = madeFrom(it, to, true);
        made.details.insert(QStringLiteral("saved"), to);
        o.yes.append(made);
    }
    return o;
}

ActionOutcome filesRename(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString pattern = ctx.set.value("pattern").toString();
    for (int k = 0; k < items.size(); ++k) {
        const Item &it = items.at(k);
        const int n = ctx.first + k + 1, total = qMax(ctx.total, int(items.size()));
        const QString newStem = patternNameFor(pattern, it, n, total);
        if (!it.isFile()) {   // text: its name changes, for a Save after it
            Item t = it;
            t.stem = newStem;
            o.yes.append(t);
            continue;
        }
        const QString name = newStem + suffixOf(it.path);
        const QString dir = QFileInfo(it.path).absolutePath();
        if (ctx.tryOnly) {
            ctx.result->notes.append(tr("%1 would be renamed %2").arg(fileName(it.path), name));
            if (ctx.result->samples.isEmpty()) ctx.result->samples.append(QVariantMap{{"name", name}});
            Item t = it;
            t.stem = QFileInfo(name).completeBaseName();
            o.yes.append(t);
            continue;
        }
        if (fileName(it.path) == name) { o.yes.append(it); continue; }
        const QString to = placeIn(dir, name, QStringLiteral("number"));
        if (to.isEmpty() || !QFile::rename(it.path, to)) return fail(tr("%1 couldn’t be renamed %2").arg(fileName(it.path), name), QStringLiteral("failed"));
        Item t = madeFrom(it, to, it.original);
        t.stem = QFileInfo(to).completeBaseName();
        ctx.log = fileName(to);
        o.yes.append(t);
    }
    return o;
}

ActionOutcome filesZip(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    if (items.isEmpty()) return o;
    const QString stem = patternNameFor(ctx.set.value("pattern").toString(), items.first(), 1, 1);
    const QString to = ctx.dir + u'/' + stem + QStringLiteral(".zip");
    struct archive *a = archive_write_new();
    archive_write_set_format_zip(a);
    if (archive_write_open_filename(a, QFile::encodeName(to).constData()) != ARCHIVE_OK) {
        const QString why = QString::fromUtf8(archive_error_string(a));
        archive_write_free(a);
        return fail(tr("The .zip couldn’t be made: ") + why);
    }
    QStringList used;
    for (const Item &item : items) {
        if (item.isGo()) continue;
        Item it = item;
        if (!it.isFile()) {
            it.path = textAsFile(ctx, item, item.stem);
            if (it.path.isEmpty()) { archive_write_free(a); return fail(tr("The text couldn’t be written (is the disk full?)"), QStringLiteral("noroom")); }
        }
        QFile f(it.path);
        if (!f.open(QIODevice::ReadOnly)) { archive_write_free(a); return fail(tr("%1 couldn’t be read").arg(fileName(it.path))); }
        QString name = fileName(it.path);
        for (int i = 2; used.contains(name); ++i) name = QFileInfo(it.path).completeBaseName() + u' ' + QString::number(i) + suffixOf(it.path);
        used.append(name);
        struct archive_entry *e = archive_entry_new();
        archive_entry_set_pathname_utf8(e, name.toUtf8().constData());
        archive_entry_set_size(e, f.size());
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        archive_entry_set_mtime(e, QFileInfo(f).lastModified().toSecsSinceEpoch(), 0);
        archive_write_header(a, e);
        while (!f.atEnd()) {
            const QByteArray chunk = f.read(1 << 20);
            if (archive_write_data(a, chunk.constData(), size_t(chunk.size())) < 0) {
                archive_entry_free(e);
                archive_write_free(a);
                return fail(tr("The .zip couldn’t be written (is the disk full?)"), QStringLiteral("noroom"));
            }
        }
        archive_entry_free(e);
    }
    archive_write_close(a);
    archive_write_free(a);
    Item made = madeFrom(items.first(), to);
    made.stem = stem;
    o.yes.append(made);
    ctx.result->samples.append(QVariantMap{{"path", to}, {"size", QFileInfo(to).size()}, {"count", items.size()}});
    return o;
}

// ---- Pictures ---------------------------------------------------------------------------------

// A PNG a box changed: packed tightly, and without an alpha channel when no
// pixel is see-through, so a resized PNG doesn't come out bigger than the
// picture it came from. (Zirah Pictures' encoder asks Qt for compression 1,
// which Qt 6 reads as 1 in 100: next to none.) Details carried over.
bool opaque(const QImage &img)
{
    if (!img.hasAlphaChannel()) return true;
    const QImage a = img.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < a.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        for (int x = 0; x < a.width(); ++x)
            if (qAlpha(line[x]) != 255) return false;
    }
    return true;
}

QString savePng(const QImage &picture, const Item &it, bool keepLocation, const QString &to, Item *out)
{
    QImage img = picture;
    if (img.colorSpace().isValid() && img.colorSpace() != QColorSpace(QColorSpace::SRgb))
        img = img.convertedToColorSpace(QColorSpace(QColorSpace::SRgb));
    img = opaque(img) ? img.convertToFormat(QImage::Format_RGB888) : img.convertToFormat(QImage::Format_ARGB32);
    QSaveFile f(to);
    if (!f.open(QIODevice::WriteOnly)) return f.errorString();
    QImageWriter w(&f, "png");
    // PNG: Qt maps quality 0-100 onto zlib 9-0 (its compression ratio runs 0-100, so 1 or 9 is
    // next to none). 30 measured on a 1600x1000 picture: 918 KB in 0.34 s; 0 was 841 KB in 4.5 s
    w.setQuality(30);
    if (!w.write(img)) { f.cancelWriting(); return w.errorString(); }
    if (!f.commit()) return f.errorString();
    Pictures::copyDetails(it.path, to, true, keepLocation);   // a picture without any isn't an error
    *out = madeFrom(it, to);
    return {};
}

// Save a changed picture into the box's folder, as the same kind when Zirah
// can write it (else JPEG), with the details carried over
QString savePic(ActionContext &ctx, const QImage &img, const Item &it, QString kindWanted, int quality, bool keepLocation, Item *out)
{
    QString kind = kindWanted.isEmpty() ? Pictures::kindForSuffix(QFileInfo(it.path).suffix().toLower()) : kindWanted;
    const Pictures::SaveKind *sk = kind.isEmpty() ? nullptr : Pictures::saveKind(kind);
    if (!sk || !sk->available) { kind = QStringLiteral("jpeg"); sk = Pictures::saveKind(kind); }
    const QString to = ctx.dir + u'/' + QFileInfo(it.path).completeBaseName() + u'.' + (sk ? sk->suffix : QStringLiteral("jpg"));
    if (kind == QLatin1String("png")) return savePng(img, it, keepLocation, to, out);
    Pictures::SaveOptions so;
    so.kind = kind;
    so.quality = quality;
    so.keepDetails = true;
    so.keepLocation = keepLocation;
    so.originalPath = it.path;
    const QString err = Pictures::savePicture(img, to, so);
    if (!err.isEmpty()) return err;
    *out = madeFrom(it, to);
    return {};
}

void sample(ActionContext &ctx, const Item &it)
{
    if (!ctx.result->samples.isEmpty()) return;
    QImageReader r(it.path);
    QSize s = r.size();
    ctx.result->samples.append(QVariantMap{{"path", it.path}, {"size", QFileInfo(it.path).size()}, {"w", s.width()}, {"h", s.height()}});
}

ActionOutcome picturesEach(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString id = ctx.node->action;
    for (const Item &it : items) {
        if (stopped(ctx)) return fail(tr("Stopped"), QStringLiteral("stopped"));
        Item out;
        if (id == QLatin1String("pictures.nolocation")) {
            const QString to = ctx.dir + u'/' + fileName(it.path);
            QFile::remove(to);
            if (!QFile::copy(it.path, to)) return fail(tr("%1 couldn’t be read").arg(fileName(it.path)));
            QFile(to).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
            const QString err = ctx.set.value("all").toBool() ? Pictures::removeAllDetails(to) : Pictures::removeLocation(to);
            if (!err.isEmpty()) {
                // Kinds whose details can't be changed in place: written again, without them
                QString rerr;
                const QImage img = Pictures::readPicture(it.path, &rerr);
                if (img.isNull()) return fail(tr("%1 isn’t a picture Zirah can read").arg(fileName(it.path)));
                QFile::remove(to);
                const QString serr = savePic(ctx, img, it, {}, 92, false, &out);
                if (!serr.isEmpty()) return fail(tr("%1 couldn’t be saved: %2").arg(fileName(it.path), serr));
            } else {
                out = madeFrom(it, to);
            }
            o.yes.append(out);
            sample(ctx, out);
            continue;
        }
        QString rerr;
        QImage img = Pictures::readPicture(it.path, &rerr);
        if (img.isNull()) return fail(tr("%1 isn’t a picture Zirah can read").arg(fileName(it.path)), QStringLiteral("failed"));
        QString kind;
        int quality = 90;
        if (id == QLatin1String("pictures.resize")) {
            const int w = qBound(16, ctx.set.value("width").toInt(), 16384);
            const bool keep = ctx.set.value("keep").toBool();
            const int h = keep ? qMax(1, qRound(double(img.height()) * w / qMax(1, img.width()))) : qBound(16, ctx.set.value("height").toInt(), 16384);
            const bool smaller = ctx.set.value("smaller").toBool();
            if (!(smaller && img.width() <= w && (keep || img.height() <= h)))
                img = img.scaled(w, h, keep ? Qt::KeepAspectRatio : Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        } else if (id == QLatin1String("pictures.jpeg")) {
            kind = QStringLiteral("jpeg");
            quality = qBound(10, ctx.set.value("quality").toInt(), 100);
        } else if (id == QLatin1String("pictures.rotate")) {
            const int turn = ctx.set.value("turn").toString().toInt();   // "auto" = 0: readPicture made it upright already
            if (turn) img = img.transformed(QTransform().rotate(turn), Qt::SmoothTransformation);
        } else if (id == QLatin1String("pictures.crop")) {
            const QString shape = ctx.set.value("shape").toString();
            double ratio = 1.0;
            if (shape.contains(u':')) ratio = shape.section(u':', 0, 0).toDouble() / qMax(1.0, shape.section(u':', 1, 1).toDouble());
            const double now = double(img.width()) / qMax(1, img.height());
            QRect r = img.rect();
            if (now > ratio) { const int w = qRound(img.height() * ratio); r = QRect((img.width() - w) / 2, 0, w, img.height()); }
            else { const int h = qRound(img.width() / ratio); r = QRect(0, (img.height() - h) / 2, img.width(), h); }
            img = img.copy(r);
        }
        const QString serr = savePic(ctx, img, it, kind, quality, true, &out);
        if (!serr.isEmpty()) return fail(tr("%1 couldn’t be saved: %2").arg(fileName(it.path), serr));
        o.yes.append(out);
        sample(ctx, out);
    }
    return o;
}

// ---- PDFs -------------------------------------------------------------------------------------

QByteArray jpegOf(const QImage &img, int quality)
{
    Pictures::SaveOptions so;
    so.kind = QStringLiteral("jpeg");
    so.quality = quality;
    so.keepDetails = false;
    QImage flat(img.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    { QPainter p(&flat); p.drawImage(0, 0, img); }
    return Pictures::encode(flat, so);
}

bool readPdfBytes(const Item &it, QByteArray *bytes, QString *error)
{
    QFile f(it.path);
    if (f.size() > pdfrender::kMaxPdfBytes) { *error = tr("%1 is too big for Zirah Reader").arg(fileName(it.path)); return false; }
    if (!f.open(QIODevice::ReadOnly)) { *error = tr("%1 couldn’t be read").arg(fileName(it.path)); return false; }
    *bytes = f.readAll();
    return true;
}

// Opens it in the safe reader; the pages' sizes in points
bool openPdf(ActionContext &ctx, const Item &it, QList<QSizeF> *pages, QString *error)
{
    QByteArray bytes;
    if (!readPdfBytes(it, &bytes, error)) return false;
    pdfrender::Client *c = ctx.pdf();
    if (!c || !c->ensure(bytes.size())) { *error = tr("the safe PDF reader didn’t start"); return false; }
    const pdfrender::Reply r = c->call(QStringLiteral("open"), QCborMap{{QLatin1String("pdf"), bytes}}, 60000);
    if (!r.ok) { *error = tr("%1 couldn’t be opened (%2)").arg(fileName(it.path), r.error); return false; }
    const QCborMap m = r.result.toMap();
    if (m.value(QLatin1String("status")).toString() == QLatin1String("password")) { *error = tr("%1 has a password").arg(fileName(it.path)); return false; }
    if (m.value(QLatin1String("status")).toString() != QLatin1String("ok")) { *error = tr("%1 isn’t a PDF Zirah can read").arg(fileName(it.path)); return false; }
    const QCborArray ps = m.value(QLatin1String("pages")).toArray();
    for (const QCborValue &p : ps) {
        const QCborArray a = p.toArray();
        double w = 0, h = 0;
        if (!pdfrender::Reader::realOf(a.at(0), 1, 20000, &w) || !pdfrender::Reader::realOf(a.at(1), 1, 20000, &h)) { *error = tr("the safe PDF reader gave a page it shouldn’t"); return false; }
        pages->append(QSizeF(w, h));
        if (pages->size() > 5000) break;
    }
    return true;
}

ActionOutcome pdfMake(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    if (items.isEmpty()) return o;
    const QString page = ctx.set.value("page").toString();
    QList<JpegPage> pages;
    for (const Item &it : items) {
        if (stopped(ctx)) return fail(tr("Stopped"), QStringLiteral("stopped"));
        QString err;
        const QImage img = Pictures::readPicture(it.path, &err);
        if (img.isNull()) return fail(tr("%1 isn’t a picture Zirah can read").arg(fileName(it.path)));
        JpegPage p;
        // At 150 dpi a 4000-pixel photo is a 68 cm page: sized as if 150 dpi, A4/Letter fit inside with margins
        const QSizeF natural(img.width() * 72.0 / 150.0, img.height() * 72.0 / 150.0);
        QImage onPage = img;
        if (page == QLatin1String("a4") || page == QLatin1String("letter")) {
            const QSizeF sheet = page == QLatin1String("a4") ? QSizeF(595.28, 841.89) : QSizeF(612, 792);
            const bool wide = img.width() > img.height();
            p.page = wide ? sheet.transposed() : sheet;
            const QSizeF room(p.page.width() - 72, p.page.height() - 72);
            const QSizeF fit = natural.scaled(room, Qt::KeepAspectRatio);
            p.place = QRectF((p.page.width() - fit.width()) / 2, (p.page.height() - fit.height()) / 2, fit.width(), fit.height());
            // Printed sharp at 200 dpi; more pixels than that only make the PDF bigger
            const QSize sharp(qCeil(fit.width() * 200.0 / 72.0), qCeil(fit.height() * 200.0 / 72.0));
            if (img.width() > sharp.width() || img.height() > sharp.height())
                onPage = img.scaled(sharp, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        } else {
            p.page = natural;
            p.place = QRectF(QPointF(0, 0), natural);
        }
        p.jpeg = jpegOf(onPage, 85);
        p.pixels = onPage.size();
        pages.append(p);
    }
    const QString stem = patternNameFor(ctx.set.value("pattern").toString(), items.first(), 1, 1);
    const QString to = ctx.dir + u'/' + stem + QStringLiteral(".pdf");
    QSaveFile f(to);
    if (!f.open(QIODevice::WriteOnly) || f.write(pdfOfJpegs(pages)) < 0 || !f.commit()) return fail(tr("The PDF couldn’t be written (is the disk full?)"), QStringLiteral("noroom"));
    Item made = madeFrom(items.first(), to);
    made.stem = stem;
    o.yes.append(made);
    ctx.result->samples.append(QVariantMap{{"path", to}, {"size", QFileInfo(to).size()}, {"pages", pages.size()}});
    return o;
}

ActionOutcome pdfCombine(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    if (items.isEmpty()) return o;
    QCborArray pdfs;
    qint64 total = 0;
    for (const Item &it : items) {
        QByteArray b;
        QString err;
        if (!readPdfBytes(it, &b, &err)) return fail(err);
        total += b.size();
        pdfs.append(b);
    }
    if (total > pdfrender::kMaxPdfBytes) return fail(tr("Together they’re too big for Zirah Reader"));
    pdfrender::Client *c = ctx.pdf();
    if (!c || !c->ensure(total)) return fail(tr("the safe PDF reader didn’t start"));
    const pdfrender::Reply r = c->call(QStringLiteral("combine"), QCborMap{{QLatin1String("pdfs"), pdfs}}, 300000, total * 3 + (64 << 20));
    if (!r.ok) return fail(tr("The PDFs couldn’t be combined (%1)").arg(r.detail.isEmpty() ? r.error : r.detail));
    const QByteArray pdf = r.result.toMap().value(QLatin1String("pdf")).toByteArray();
    if (!pdf.startsWith("%PDF")) return fail(tr("the safe PDF reader gave something that isn’t a PDF"));
    const QString stem = patternNameFor(ctx.set.value("pattern").toString(), items.first(), 1, 1);
    const QString to = ctx.dir + u'/' + stem + QStringLiteral(".pdf");
    QSaveFile f(to);
    if (!f.open(QIODevice::WriteOnly) || f.write(pdf) < 0 || !f.commit()) return fail(tr("The PDF couldn’t be written (is the disk full?)"), QStringLiteral("noroom"));
    Item made = madeFrom(items.first(), to);
    made.stem = stem;
    o.yes.append(made);
    ctx.result->samples.append(QVariantMap{{"path", to}, {"size", pdf.size()}, {"count", items.size()}});
    return o;
}

ActionOutcome pdfShrink(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const double dpi = ctx.set.value("dpi").toString() == QLatin1String("100") ? 100 : 150;
    const int quality = qBound(20, ctx.set.value("quality").toInt(), 95);
    for (const Item &it : items) {
        QList<QSizeF> sizes;
        QString err;
        if (!openPdf(ctx, it, &sizes, &err)) return fail(err);
        QList<JpegPage> pages;
        for (int i = 0; i < sizes.size(); ++i) {
            if (stopped(ctx)) return fail(tr("Stopped"), QStringLiteral("stopped"));
            const double scale = dpi / 72.0;
            const int w = qBound(1, int(std::ceil(sizes.at(i).width() * scale)), pdfrender::kMaxSide);
            const int h = qBound(1, int(std::ceil(sizes.at(i).height() * scale)), pdfrender::kMaxSide);
            QImage pic;
            const pdfrender::Reply r = ctx.pdf()->render(QCborMap{{QLatin1String("page"), i}, {QLatin1String("scale"), scale}, {QLatin1String("x"), 0},
                                                                          {QLatin1String("y"), 0}, {QLatin1String("w"), w}, {QLatin1String("h"), h}, {QLatin1String("gray"), false}},
                                                                 w, h, false, &pic, nullptr, 120000);
            if (!r.ok || pic.isNull()) return fail(tr("Page %1 of %2 couldn’t be drawn").arg(i + 1).arg(fileName(it.path)));
            JpegPage p;
            p.jpeg = jpegOf(pic, quality);
            p.pixels = pic.size();
            p.page = sizes.at(i);
            p.place = QRectF(QPointF(0, 0), sizes.at(i));
            pages.append(p);
        }
        const QByteArray pdf = pdfOfJpegs(pages);
        const qint64 before = QFileInfo(it.path).size();
        if (pdf.size() >= before) {
            // Already small: it goes on as it was
            ctx.result->notes.append(tr("%1 is already small; it goes on as it was").arg(fileName(it.path)));
            o.yes.append(it);
            continue;
        }
        const QString to = ctx.dir + u'/' + fileName(it.path);
        QSaveFile f(to);
        if (!f.open(QIODevice::WriteOnly) || f.write(pdf) < 0 || !f.commit()) return fail(tr("The PDF couldn’t be written (is the disk full?)"), QStringLiteral("noroom"));
        o.yes.append(madeFrom(it, to));
        if (ctx.result->samples.isEmpty()) ctx.result->samples.append(QVariantMap{{"path", to}, {"size", pdf.size()}, {"before", before}, {"pages", pages.size()}});
    }
    return o;
}

ActionOutcome pdfText(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    for (const Item &it : items) {
        QList<QSizeF> sizes;
        QString err;
        if (!openPdf(ctx, it, &sizes, &err)) return fail(err);
        QStringList pages;
        qint64 size = 0;
        for (int i = 0; i < sizes.size(); ++i) {
            if (stopped(ctx)) return fail(tr("Stopped"), QStringLiteral("stopped"));
            const pdfrender::Reply r = ctx.pdf()->call(QStringLiteral("text"), QCborMap{{QLatin1String("page"), i}});
            if (!r.ok) return fail(tr("Page %1 of %2 couldn’t be read").arg(i + 1).arg(fileName(it.path)));
            pages.append(r.result.toMap().value(QLatin1String("text")).toString());
            size += pages.last().size();
            if (size > (8 << 20)) break;   // 8 MB of text is a lot of books
        }
        Item t = textFrom(it, pages.join(QStringLiteral("\n\f\n")));
        t.details.insert(QStringLiteral("pages"), int(sizes.size()));
        o.yes.append(t);
        if (ctx.result->samples.isEmpty()) ctx.result->samples.append(QVariantMap{{"text", t.text.left(400)}, {"pages", sizes.size()}});
    }
    return o;
}

// ---- Decide, tell, advanced -------------------------------------------------------------------

ActionOutcome decideIf(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString test = ctx.set.value("test").toString();
    for (const Item &it : items) {
        bool yes = false;
        const QFileInfo fi(it.path);
        const bool file = it.isFile();
        if (test == QLatin1String("bigger")) yes = file ? fi.size() > qint64(ctx.set.value("mb").toDouble() * 1024 * 1024) : it.text.toUtf8().size() > qint64(ctx.set.value("mb").toDouble() * 1024 * 1024);
        else if (test == QLatin1String("smaller")) yes = file ? fi.size() < qint64(ctx.set.value("mb").toDouble() * 1024 * 1024) : it.text.toUtf8().size() < qint64(ctx.set.value("mb").toDouble() * 1024 * 1024);
        else if (test == QLatin1String("wider") && file) {
            QImageReader r(it.path);
            r.setAutoTransform(true);
            QSize s = r.size();
            if (!s.isValid()) { QString e; s = Pictures::readPicture(it.path, &e).size(); }
            yes = s.width() > ctx.set.value("px").toInt();
        } else if (test == QLatin1String("name")) {
            const QString has = ctx.set.value("has").toString();
            yes = !has.isEmpty() && (file ? fi.fileName() : it.stem).contains(has, Qt::CaseInsensitive);
        } else if (test == QLatin1String("picture")) yes = file && kindOfFile(it.path) == QLatin1String("pictures");
        else if (test == QLatin1String("pdf")) yes = file && kindOfFile(it.path) == QLatin1String("pdf");
        else if (test == QLatin1String("folder")) yes = file && fi.isDir();
        else if (test == QLatin1String("older")) {
            const qint64 days = qint64(ctx.set.value("days").toDouble() * 86400.0);
            yes = file && fi.exists() && fi.lastModified().secsTo(QDateTime::currentDateTime()) > days;
        } else if (test == QLatin1String("texthas")) {
            const QString has = ctx.set.value("has").toString();
            yes = !has.isEmpty() && textOf(it).contains(has, Qt::CaseInsensitive);
        } else if (test == QLatin1String("empty")) {
            yes = it.isGo() || textOf(it).trimmed().isEmpty();
        } else if (test == QLatin1String("detail")) {
            const QString key = ctx.set.value("key").toString().trimmed();
            // The detail as the boxes before wrote it, or one Zirah finds ({ext}, {size})
            QString v = it.details.contains(key) ? it.details.value(key).toString() : fillDetails(u'{' + key + u'}', it);
            if (v == u'{' + key + u'}') v.clear();
            yes = v.trimmed().compare(ctx.set.value("value").toString().trimmed(), Qt::CaseInsensitive) == 0;
        }
        (yes ? o.yes : o.no).append(it);
        ctx.log = yes ? tr("Yes") : tr("No");
        if (ctx.result->samples.isEmpty())
            ctx.result->samples.append(QVariantMap{{"yes", yes}, {"size", file ? fi.size() : qint64(it.text.size())}, {"name", file ? fi.fileName() : itemLabel(it)}});
    }
    return o;
}

ActionOutcome tellNotify(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    o.yes = items;
    if (items.isEmpty()) return o;
    QString text = ctx.set.value("text").toString();
    // {count} as words ("3 pictures"), then the first item's details
    const int total = qMax(ctx.total, int(items.size()));
    text.replace(QStringLiteral("{count}"), kindWord(kindOfItem(items.first()), total));
    text = fillDetails(text, items.first(), ctx.first + 1, total);
    if (ctx.tryOnly) {
        ctx.result->notes.append(tr("A notification would say “%1”").arg(text));
        return o;
    }
    ctx.log = text;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                    QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    m << QStringLiteral("Zirah Workflows") << uint(0) << QStringLiteral("zirah-workflows") << ctx.flowName << text << QStringList()
      << QVariantMap{{"desktop-entry", QStringLiteral("org.zirah.Workflows")}} << int(-1);
    QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
    return o;
}
} // namespace

namespace act
{
// The environment a command gets: details as $WF_NAME, $WF_EXIT… (letters,
// digits and _ only, each at most 64 KB), with the workflow and the run
QProcessEnvironment commandEnvironment(const ActionContext &ctx, const Item &it, int n, int total)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const auto put = [&](const QString &key, const QString &value) {
        QString k = key.toUpper();
        k.replace(QRegularExpression(QStringLiteral("[^A-Z0-9_]")), QStringLiteral("_"));
        env.insert(QStringLiteral("WF_") + k, value.left(64 * 1024));
    };
    for (auto d = it.details.cbegin(); d != it.details.cend(); ++d) put(d.key(), d.value().toString());
    put(QStringLiteral("name"), it.stem);
    put(QStringLiteral("n"), QString::number(n));
    put(QStringLiteral("count"), QString::number(total));
    put(QStringLiteral("flow"), ctx.flowName);
    put(QStringLiteral("run"), ctx.runId);
    put(QStringLiteral("by"), ctx.by);
    if (it.isFile()) put(QStringLiteral("file"), it.path);
    return env;
}

// Runs shell text for one item: $1 the file (text: a file holding it), the
// text on its input, details in $WF_…. At most 30 minutes.
ActionOutcome runShell(ActionContext &ctx, const QString &program, const QStringList &args, const Item &it, const QString &workDir, const QString &shownName)
{
    QProcess p;
    if (!workDir.isEmpty() && QFileInfo(workDir).isDir()) p.setWorkingDirectory(workDir);
    const int total = qMax(ctx.total, 1);
    p.setProcessEnvironment(commandEnvironment(ctx, it, ctx.first + 1, total));
    p.setProcessChannelMode(QProcess::SeparateChannels);
    QElapsedTimer t;
    t.start();
    p.start(program, args);
    if (!p.waitForStarted(10000)) return fail(tr("The command didn’t start"));
    if (it.hasText) p.write(it.text.toUtf8());
    p.closeWriteChannel();
    QByteArray out, err;
    const qint64 maxOut = 8 << 20;
    while (!p.waitForFinished(250)) {
        out += p.readAllStandardOutput();
        err += p.readAllStandardError();
        if (out.size() > maxOut) out = out.left(maxOut);
        if (err.size() > (1 << 20)) err = err.right(1 << 20);
        if (stopped(ctx) || t.elapsed() > 30 * 60 * 1000) {
            p.kill();
            p.waitForFinished(2000);
            return fail(t.elapsed() > 30 * 60 * 1000 ? tr("The command took more than 30 minutes and was stopped") : tr("Stopped"), QStringLiteral("stopped"));
        }
    }
    out += p.readAllStandardOutput();
    err += p.readAllStandardError();
    if (out.size() > maxOut) out = out.left(maxOut);
    const QString printed = QString::fromUtf8(out);
    const QString said = (printed + QString::fromUtf8(err)).trimmed();
    ctx.log = said.right(4000);
    const int code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : 128 + 9;
    QVariantMap details{{"exit", code}, {"output", printed.trimmed().right(4000)}, {"took", qRound(t.elapsed() / 100.0) / 10.0}};
    if (code != 0) {
        const QString last = QString::fromUtf8(err).trimmed().section(u'\n', -1);
        ActionOutcome o = fail(tr("The command stopped with code %1 for %2%3").arg(code).arg(shownName, last.isEmpty() ? QString() : QStringLiteral(": ") + last.right(300)));
        o.details = details;
        return o;
    }
    ActionOutcome o;
    Item next = ctx.set.value("gives").toString() == QLatin1String("printed") ? textFrom(it, printed) : it;
    for (auto d = details.cbegin(); d != details.cend(); ++d) next.details.insert(d.key(), d.value());
    o.yes.append(next);
    if (!said.isEmpty()) ctx.result->notes.append(said.section(u'\n', -1).right(300));
    return o;
}

// Everything that came in, as one item for a command run once: the first
// file (for its folder and details), with all the texts on its input
Item allInOne(const QList<Item> &items)
{
    if (items.isEmpty()) return Item::go();
    Item all = items.first();
    QStringList texts;
    for (const Item &it : items)
        if (it.hasText) texts.append(it.text);
    all.hasText = !texts.isEmpty();
    all.text = texts.join(u'\n');
    return all;
}

// What a command run once gives on: what came in (with its details) or the one text it printed
ActionOutcome onceFor(ActionContext &ctx, const QList<Item> &items, const ActionOutcome &one)
{
    ActionOutcome o;
    const QVariantMap details = one.yes.isEmpty() ? QVariantMap() : one.yes.first().details;
    if (ctx.set.value("gives").toString() == QLatin1String("printed")) {
        Item t = textFrom(items.isEmpty() ? Item::go() : items.first(), one.yes.isEmpty() ? QString() : one.yes.first().text);
        for (auto d = details.cbegin(); d != details.cend(); ++d) t.details.insert(d.key(), d.value());
        o.yes.append(t);
        return o;
    }
    for (Item it : items) {
        for (auto d = details.cbegin(); d != details.cend(); ++d) it.details.insert(d.key(), d.value());
        o.yes.append(it);
    }
    return o;
}

// What $1 is for an item: its path, or a file holding its text
QString argumentFor(ActionContext &ctx, const Item &it)
{
    if (it.isFile()) return it.path;
    if (!it.hasText) return {};
    return textAsFile(ctx, it, it.stem.isEmpty() ? QStringLiteral("text") : it.stem);
}
} // namespace act

namespace
{
ActionOutcome advancedCommand(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString command = ctx.set.value("command").toString();
    if (command.trimmed().isEmpty()) return fail(tr("Run a command has no command yet"), QStringLiteral("refused"));
    if (ctx.set.value("each").toString() == QLatin1String("once")) {
        if (ctx.tryOnly) {
            ctx.result->notes.append(tr("The command would run once for %1 (not while trying)").arg(kindWord(items.isEmpty() ? QStringLiteral("files") : kindOfItem(items.first()), int(items.size()))));
            return act::onceFor(ctx, items, {});
        }
        QStringList args{QStringLiteral("-c"), command, QStringLiteral("sh")};
        for (const Item &it : items) {
            const QString arg = act::argumentFor(ctx, it);
            if (!arg.isEmpty()) args.append(arg);
        }
        const Item all = act::allInOne(items);
        const QString dir = all.isFile() ? QFileInfo(all.path).absolutePath() : QDir::homePath();
        ActionOutcome one = act::runShell(ctx, QStringLiteral("/bin/sh"), args, all, dir, kindWord(kindOfItem(all), int(items.size())));
        if (!one.error.isEmpty()) return one;
        return act::onceFor(ctx, items, one);
    }
    for (const Item &it : items) {
        const QString shown = it.isFile() ? fileName(it.path) : itemLabel(it);
        if (ctx.tryOnly) {
            ctx.result->notes.append(tr("The command would run for %1 (not while trying)").arg(shown));
            Item next = ctx.set.value("gives").toString() == QLatin1String("printed") ? textFrom(it, QString()) : it;
            o.yes.append(next);
            continue;
        }
        const QString arg = act::argumentFor(ctx, it);
        const QString dir = it.isFile() ? QFileInfo(it.path).absolutePath() : QDir::homePath();
        ActionOutcome one = act::runShell(ctx, QStringLiteral("/bin/sh"), {QStringLiteral("-c"), command, QStringLiteral("sh"), arg}, it, dir, shown);
        if (!one.error.isEmpty()) return one;
        o.yes += one.yes;
    }
    return o;
}
} // namespace

ActionOutcome runAction(ActionContext &ctx, const QList<Item> &items)
{
    const QString id = ctx.node->action;
    QDir().mkpath(ctx.dir);
    ctx.log.clear();
    if (id == QLatin1String("start")) { ActionOutcome o; o.yes = items; return o; }
    if (id == QLatin1String("files.copy")) return filesPlace(ctx, items, QStringLiteral("copy"));
    if (id == QLatin1String("files.move")) return filesPlace(ctx, items, QStringLiteral("move"));
    if (id == QLatin1String("files.save")) return filesPlace(ctx, items, QStringLiteral("save"));
    if (id == QLatin1String("files.rename")) return filesRename(ctx, items);
    if (id == QLatin1String("files.zip")) return filesZip(ctx, items);
    if (id.startsWith(QLatin1String("pictures."))) return picturesEach(ctx, items);
    if (id == QLatin1String("pdf.make")) return pdfMake(ctx, items);
    if (id == QLatin1String("pdf.combine")) return pdfCombine(ctx, items);
    if (id == QLatin1String("pdf.shrink")) return pdfShrink(ctx, items);
    if (id == QLatin1String("pdf.text")) return pdfText(ctx, items);
    if (id == QLatin1String("decide.if")) return decideIf(ctx, items);
    if (id == QLatin1String("tell.notify")) return tellNotify(ctx, items);
    if (id == QLatin1String("advanced.command")) return advancedCommand(ctx, items);
    if (id.startsWith(QLatin1String("text.")) || id.startsWith(QLatin1String("clip."))) return act::textAction(ctx, items);
    if (action(id)) return act::moreAction(ctx, items);
    return fail(tr("Zirah doesn’t know the action “%1”").arg(id), QStringLiteral("refused"));
}

// ---- A PDF of JPEG pages ------------------------------------------------------------------------
// The smallest PDF that holds pictures well: each page one JPEG (DCTDecode),
// drawn into its place. Written by hand so the JPEG goes in as it is.
QByteArray pdfOfJpegs(const QList<JpegPage> &pages)
{
    QByteArray out("%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
    QList<qint64> offsets;
    auto obj = [&](const QByteArray &body) {
        offsets.append(out.size());
        out += QByteArray::number(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
        return int(offsets.size());
    };
    auto num = [](double v) { return QByteArray::number(v, 'f', 2); };
    // 1: catalog, 2: pages (filled in after), then per page: image, content, page
    offsets.append(0); offsets.append(0);
    out.reserve(out.size() + std::accumulate(pages.begin(), pages.end(), qint64(0), [](qint64 a, const JpegPage &p) { return a + p.jpeg.size() + 512; }));
    QList<int> pageIds;
    for (const JpegPage &p : pages) {
        const int img = obj("<< /Type /XObject /Subtype /Image /Width " + QByteArray::number(p.pixels.width()) + " /Height " + QByteArray::number(p.pixels.height()) +
                            " /ColorSpace /" + (p.gray ? "DeviceGray" : "DeviceRGB") + " /BitsPerComponent 8 /Filter /DCTDecode /Length " +
                            QByteArray::number(p.jpeg.size()) + " >>\nstream\n" + p.jpeg + "\nendstream");
        const QRectF r = p.place;
        const QByteArray content = "q " + num(r.width()) + " 0 0 " + num(r.height()) + " " + num(r.x()) + " " + num(p.page.height() - r.y() - r.height()) + " cm /Im0 Do Q";
        const int cs = obj("<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");
        const int pg = obj("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + num(p.page.width()) + " " + num(p.page.height()) + "] /Resources << /XObject << /Im0 " +
                           QByteArray::number(img) + " 0 R >> >> /Contents " + QByteArray::number(cs) + " 0 R >>");
        pageIds.append(pg);
    }
    // The catalog and the page tree, in their numbered places
    QByteArray kids;
    for (int id : pageIds) kids += QByteArray::number(id) + " 0 R ";
    const QByteArray catalog = "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";
    const QByteArray tree = "2 0 obj\n<< /Type /Pages /Kids [" + kids + "] /Count " + QByteArray::number(pageIds.size()) + " >>\nendobj\n";
    offsets[0] = out.size(); out += catalog;
    offsets[1] = out.size(); out += tree;
    const qint64 xref = out.size();
    out += "xref\n0 " + QByteArray::number(offsets.size() + 1) + "\n0000000000 65535 f \n";
    for (qint64 off : offsets) out += QByteArray::number(off).rightJustified(10, '0') + " 00000 n \n";
    out += "trailer\n<< /Size " + QByteArray::number(offsets.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
    return out;
}
}
