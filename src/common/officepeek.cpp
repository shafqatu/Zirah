#include "officepeek.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>

namespace officepeek
{
QString kindOf(const QString &path)
{
    static const QStringList documents{"docx", "docm", "dotx", "dotm", "doc", "dot", "odt", "ott", "rtf"};
    static const QStringList sheets{"xlsx", "xlsm", "xltx", "xltm", "xls", "xlt", "ods", "ots"};
    static const QStringList slides{"pptx", "pptm", "ppsx", "ppsm", "potx", "potm", "ppt", "pps", "pot", "odp", "otp"};
    const QString ext = QFileInfo(path).suffix().toLower();
    if (documents.contains(ext)) return QStringLiteral("document");
    if (sheets.contains(ext)) return QStringLiteral("sheet");
    if (slides.contains(ext)) return QStringLiteral("slides");
    return {};
}

QString program()
{
    const QString test = qEnvironmentVariable("ZIRAH_OFFICE_PEEK");
    if (!test.isEmpty() && QFileInfo(test).isExecutable()) return test;
    const QString real = QStringLiteral("/usr/libexec/zirah-office-peek");
    return QFileInfo(real).isExecutable() ? real : QString();
}

Result run(const QString &mode, const QString &path, const QStringList &args, int timeoutMs, const std::atomic_bool *cancel)
{
    Result r;
    const QString exe = program();
    if (exe.isEmpty()) {
        r.error = QStringLiteral("Zirah's office reader isn't here");
        return r;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        r.error = f.errorString();
        return r;
    }
    if (f.size() > kMaxBytes) {
        r.error = QStringLiteral("too big to preview");
        return r;
    }
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(exe, QStringList{mode, QStringLiteral("--name"), QFileInfo(path).fileName()} + args);
    if (!p.waitForStarted(5000)) {
        r.error = QStringLiteral("the reader didn't start");
        return r;
    }
    QElapsedTimer clock;
    clock.start();
    auto timeLeft = [&] { return std::max(1, timeoutMs - int(clock.elapsed())); };
    // The whole file first (the reader reads all of it before answering)
    while (!f.atEnd()) {
        const QByteArray chunk = f.read(1 << 20);
        if (chunk.isEmpty()) break;
        p.write(chunk);
        while (p.bytesToWrite() > (4 << 20)) {
            if (!p.waitForBytesWritten(std::min(500, timeLeft())) && (clock.elapsed() > timeoutMs || p.state() != QProcess::Running)) break;
            if (cancel && cancel->load()) break;
        }
        if (clock.elapsed() > timeoutMs || (cancel && cancel->load()) || p.state() != QProcess::Running) break;
    }
    while (p.bytesToWrite() > 0 && p.state() == QProcess::Running && clock.elapsed() < timeoutMs) p.waitForBytesWritten(std::min(500, timeLeft()));
    p.closeWriteChannel();
    while (p.state() == QProcess::Running && clock.elapsed() < timeoutMs && !(cancel && cancel->load())) p.waitForFinished(std::min(250, timeLeft()));
    if (p.state() == QProcess::Running) {
        p.kill();
        p.waitForFinished(2000);
        r.error = cancel && cancel->load() ? QStringLiteral("cancelled") : QStringLiteral("This file stopped Zirah's safe reader (it took too long).");
        return r;
    }
    if (p.exitStatus() != QProcess::NormalExit) {
        r.error = QStringLiteral("This file stopped Zirah's safe reader. It may be damaged, or made to attack office apps.");
        return r;
    }
    const QByteArray all = p.readAllStandardOutput();
    const int nl = all.indexOf('\n');
    if (nl < 0) {
        r.error = QStringLiteral("the reader gave no answer");
        return r;
    }
    QJsonParseError e{};
    r.facts = QJsonDocument::fromJson(all.left(nl), &e).object();
    if (e.error != QJsonParseError::NoError) {
        r.error = QStringLiteral("the reader's answer couldn't be read");
        return r;
    }
    // Then "PNG <n>\n<bytes>" or "FILE <n>\n<bytes>", each checked against what's there
    qsizetype at = nl + 1;
    while (at < all.size()) {
        const int lineEnd = all.indexOf('\n', at);
        if (lineEnd < 0 || lineEnd - at > 32) break;
        const QByteArray head = all.mid(at, lineEnd - at);
        const qsizetype n = head.split(' ').value(1).toLongLong();
        at = lineEnd + 1;
        if (n <= 0 || at + n > all.size()) break;
        const QByteArray body = all.mid(at, n);
        at += n;
        if (head.startsWith("PNG ")) {
            QImage img;
            // Pictures it drew are never larger than 2400 × 3400
            if (img.loadFromData(body, "PNG") && img.width() <= 2400 && img.height() <= 3400 && r.pages.size() < 200) r.pages << img;
        } else if (head.startsWith("FILE ")) {
            r.file = body;
        }
    }
    r.ok = true;
    return r;
}

QImage thumbnail(const QString &path, int edge, const std::atomic_bool *cancel)
{
    const Result r = run(QStringLiteral("thumbnail"), path, {QStringLiteral("--edge"), QString::number(edge)}, 20000, cancel);
    return r.pages.value(0);
}
}
