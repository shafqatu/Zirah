// Workflows › in Files' right-click menu (fileworkflows.h).
#include "fileworkflows.h"

#include "launchtoken.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <cmath>

// Zirah Workflows' runner (src/workflows/engine) answers --list; the app
// hands a run or a new workflow to it. (A test build may point these elsewhere.)
#ifndef ZIRAH_WORKFLOW_RUNNER
#define ZIRAH_WORKFLOW_RUNNER "/usr/libexec/zirah-workflow-run"
#endif
#ifndef ZIRAH_WORKFLOWS_APP
#define ZIRAH_WORKFLOWS_APP "/usr/bin/zirah-workflows"
#endif

namespace
{
constexpr int kMaxWorkflows = 20;            // rows in the menu
constexpr int kAskMs = 1000;                 // the menu never waits longer: then there are none
constexpr qint64 kMaxAnswer = 256 * 1024;    // more than this isn't the runner's list

bool validId(const QString &id)
{
    static const QRegularExpression re(QRegularExpression::anchoredPattern(QStringLiteral("[a-z0-9][a-z0-9-]{0,47}")));
    return re.match(id).hasMatch();
}

bool validHue(const QString &hue)
{
    static const QRegularExpression re(QRegularExpression::anchoredPattern(QStringLiteral("#[0-9A-Fa-f]{6}")));
    return re.match(hue).hasMatch();
}

// A workflow's name on one line, without control characters or the
// direction marks that could disguise it, and not endless
QString cleanName(const QString &raw)
{
    QString s;
    s.reserve(qMin<qsizetype>(raw.size(), 256));
    for (const QChar c : raw) {
        const char16_t u = c.unicode();
        const bool bidi = u == 0x061C || u == 0x200E || u == 0x200F || (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069);
        s.append(bidi || c.category() == QChar::Other_Control ? QChar(u' ') : c);
    }
    s = s.simplified();
    if (s.size() > 80) {
        qsizetype n = 79;
        if (s.at(n - 1).isHighSurrogate()) --n;
        s = s.left(n) + u'…';
    }
    return s;
}

// The regular files among these (absolute) paths; folders and anything else are left out
QStringList regularFiles(const QStringList &paths)
{
    QStringList out;
    for (const QString &p : paths) {
        if (!p.startsWith(u'/')) continue;
        const QFileInfo fi(p);
        if (fi.isFile()) out.append(fi.absoluteFilePath());
    }
    out.removeDuplicates();
    return out;
}

// zirah-workflows with these arguments, detached; no shell
bool startWorkflows(const QStringList &args)
{
    const QString program = QStringLiteral(ZIRAH_WORKFLOWS_APP);
    if (!QFileInfo(program).isExecutable()) return false;
    QProcess p;
    p.setProgram(program);
    p.setArguments(args);
    p.setStandardInputFile(QProcess::nullDevice());
    // The person's click lets its window come forward (launchtoken.h)
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    if (const QString token = zirah::launchToken(); !token.isEmpty()) env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
    p.setProcessEnvironment(env);
    return p.startDetached();
}
} // namespace

FileWorkflows::FileWorkflows(QObject *parent)
    : QObject(parent)
{
}

QStringList FileWorkflows::filesFor(const QStringList &paths) const
{
    if (!QFileInfo(QStringLiteral(ZIRAH_WORKFLOW_RUNNER)).isExecutable()) return {};
    return regularFiles(paths);
}

void FileWorkflows::ask(const QStringList &files)
{
    // A newer question replaces the one still being answered
    if (m_ask) {
        m_ask->disconnect(this);
        m_ask->kill();
    }
    const quint64 serial = ++m_serial;
    m_asking = true;
    m_list.clear();
    m_kind.clear();
    emit listChanged();
    const QStringList list = regularFiles(files);
    if (list.isEmpty()) { settle(serial, {}, {}); return; }

    auto *p = new QProcess(this);
    m_ask = p;
    p->setProgram(QStringLiteral(ZIRAH_WORKFLOW_RUNNER));
    p->setArguments(QStringList{QStringLiteral("--list"), QStringLiteral("files")} + list);
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) p->deleteLater();
    });
    connect(p, &QProcess::readyReadStandardOutput, p, [p] {
        if (p->bytesAvailable() > kMaxAnswer) p->kill();
    });
    const int count = list.size();
    connect(p, &QProcess::finished, this, [this, p, serial, count](int code, QProcess::ExitStatus status) {
        if (status != QProcess::NormalExit || code != 0) settle(serial, {}, {});
        else answer(serial, p->readAllStandardOutput(), count);
    });
    connect(p, &QProcess::errorOccurred, this, [this, serial](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) settle(serial, {}, {});
    });
    // No answer within a second: none, and the runner is stopped
    QTimer::singleShot(kAskMs, p, [this, p, serial] {
        settle(serial, {}, {});
        p->disconnect(this);
        p->kill();
    });
    p->start();
}

void FileWorkflows::answer(quint64 serial, const QByteArray &out, int count)
{
    static const QSet<QString> kinds{QStringLiteral("pictures"), QStringLiteral("pdf"), QStringLiteral("text"), QStringLiteral("files")};
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(out.trimmed(), &error);
    QVariantList list;
    QString kind;
    if (error.error == QJsonParseError::NoError && doc.isArray()) {
        QSet<QString> seen;
        const QJsonArray all = doc.array();
        for (const QJsonValue &v : all) {
            if (list.size() >= kMaxWorkflows) break;
            if (!v.isObject()) continue;
            const QJsonObject o = v.toObject();
            const QJsonValue id = o.value(QLatin1String("id")), name = o.value(QLatin1String("name")), hue = o.value(QLatin1String("hue")),
                             takes = o.value(QLatin1String("takes")), fits = o.value(QLatin1String("fits"));
            if (!id.isString() || !name.isString() || !hue.isString() || !takes.isString() || !fits.isDouble()) continue;
            const QString wid = id.toString();
            if (!validId(wid) || seen.contains(wid)) continue;
            const QString label = cleanName(name.toString());
            const QString t = takes.toString();
            const double f = fits.toDouble();
            if (label.isEmpty() || !kinds.contains(t) || f < 1 || f > count || f != std::floor(f)) continue;
            seen.insert(wid);
            // A colour that isn't one is a quiet slate
            const QString h = validHue(hue.toString()) ? hue.toString().toUpper() : QStringLiteral("#64748B");
            list.append(QVariantMap{{"id", wid}, {"name", label}, {"hue", h}, {"takes", t}, {"fits", int(f)}});
            if (t != QLatin1String("files") && int(f) == count) kind = t;
        }
    }
    settle(serial, list, kind);
}

void FileWorkflows::settle(quint64 serial, const QVariantList &list, const QString &kind)
{
    if (serial != m_serial || !m_asking) return;   // an old question, or answered already
    m_asking = false;
    m_list = list;
    m_kind = kind;
    emit listChanged();
}

QString FileWorkflows::run(const QString &id, const QStringList &files)
{
    bool offered = false;
    for (const QVariant &w : std::as_const(m_list)) offered = offered || w.toMap().value(QStringLiteral("id")).toString() == id;
    if (!validId(id) || !offered) return tr("That workflow isn’t offered for these files.");
    const QStringList list = regularFiles(files);
    if (list.isEmpty()) return tr("Those files aren’t there any more.");
    QStringList args{QStringLiteral("--run"), id, QStringLiteral("--by"), QStringLiteral("files")};
    args += list;
    if (!startWorkflows(args)) return tr("Zirah Workflows didn’t start.");
    return {};
}

QString FileWorkflows::create(const QStringList &files)
{
    const QStringList list = regularFiles(files);
    if (list.isEmpty()) return tr("Those files aren’t there any more.");
    QStringList args{QStringLiteral("--new"), QStringLiteral("--files")};
    args += list;
    if (!startWorkflows(args)) return tr("Zirah Workflows didn’t start.");
    return {};
}
