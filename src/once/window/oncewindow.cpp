// SPDX-License-Identifier: GPL-3.0-or-later
#include "oncewindow.h"

#include "askopener.h"
#include "once.h"
#include "opener.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QUrl>

using namespace ferrix::once;

QString OnceWindow::s_mode, OnceWindow::s_what;

void OnceWindow::setStart(const QString &mode, const QString &what)
{
    s_mode = mode;
    s_what = what;
}

OnceWindow *OnceWindow::create(QQmlEngine *, QJSEngine *) { return new OnceWindow; }

OnceWindow::OnceWindow(QObject *parent) : QObject(parent)
{
    if (s_mode == QLatin1String("ask")) {
        readAsk();
        m_shown = true;
        return;
    }
    if (s_mode == QLatin1String("gone")) {
        m_hold = std::make_unique<Hold>(s_what, 5);   // while the card is open, its files stay
        m_shown = true;
    }
    m_soon.setSingleShot(true);
    m_soon.setInterval(60);
    connect(&m_soon, &QTimer::timeout, this, &OnceWindow::read);
    m_watch.addPath(runFolder());
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_soon.start(); });
    read();
    if (s_mode == QLatin1String("opening"))
        QTimer::singleShot(700, this, [this] {
            m_shown = true;
            emit changed();
        });
}

void OnceWindow::read()
{
    const QJsonObject o = readState(s_what);
    const QString was = m_state.value(QStringLiteral("state")).toString(), now = o.value(QLatin1String("state")).toString();
    if (s_mode == QLatin1String("opening")) {
        // Its own window is coming, it was thrown away, or there's a card of its own
        if (now != QLatin1String("starting") && now != QLatin1String("failed")) {
            emit finished();
            over();
            return;
        }
        if (now == QLatin1String("failed")) m_shown = true;
    }
    if (s_mode == QLatin1String("gone") && now != QLatin1String("gone")) {
        if (was.isEmpty()) QTimer::singleShot(0, this, &OnceWindow::over);
        return;   // the card shows what it read
    }
    m_state = o.toVariantMap();
    emit changed();
}

// ---- the question ---------------------------------------------------------------------------------

void OnceWindow::readAsk()
{
    const Kind kind = kindOf(s_what);
    QVariantMap a{{"kind", kindName(kind)}};
    if (kind == Kind::Link) {
        QString host = QUrl(s_what).host();
        if (host.startsWith(QLatin1String("www."))) host.remove(0, 4);
        a.insert("name", host);
        a.insert("app", QStringLiteral("Firefox"));
        a.insert("why", "link");
        a.insert("newSender", true);
        m_ask = a;
        return;
    }
    const QFileInfo info(s_what);
    const Origin o = originOf(s_what);
    a.insert("name", info.fileName());
    const QString id = ferrix::defaultAppFor(info.absoluteFilePath());
    a.insert("app", id.startsWith(QLatin1String("org.ferrix.")) ? ferrix::appName(id) : tr("Ferrix’s own app"));
    a.insert("normalApp", ferrix::appName(id));
    a.insert("type", QMimeDatabase().mimeTypeForFile(info).name());
    a.insert("why", whyAsk(s_what));
    a.insert("macros", hasMacros(s_what));
    // "Accounts Team <accounts@example.com>": the name, with the address beside it (names are easily made up)
    QString from = o.mailFrom;
    const qsizetype at = from.indexOf(u'<');
    const QString address = at >= 0 ? from.mid(at + 1).section(u'>', 0, 0).trimmed() : QString();
    from = (at > 0 ? from.left(at) : from).trimmed().remove(u'"');
    a.insert("from", from.isEmpty() ? address : from);
    a.insert("address", from.isEmpty() || address == from ? QString() : address);
    a.insert("newSender", o.newSender);
    a.insert("site", o.site());
    a.insert("savedBy", o.savedBy);
    m_ask = a;
}

void OnceWindow::openOnce()
{
    QProcess p;
    p.start(QStringLiteral("/usr/bin/ferrix-once"), {QStringLiteral("open"), s_what, QStringLiteral("--from"), m_ask.value("from").toString().isEmpty() ? QStringLiteral("Files") : QStringLiteral("Mail")});
    if (p.waitForFinished(20000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
        over();
        return;
    }
    m_problem = QString::fromUtf8(p.readAllStandardError()).trimmed().section(u'\n', 0, 0);
    if (m_problem.isEmpty()) m_problem = tr("It couldn’t be opened.");
    emit changed();
}

void OnceWindow::openNormally()
{
    QString why;
    if (kindOf(s_what) == Kind::Link) {
        why = ferrix::askOpener({QStringLiteral("url"), s_what});
    } else {
        rememberOpened(s_what);
        why = ferrix::openDocument(s_what, true);
    }
    if (why.isEmpty()) {
        over();
        return;
    }
    m_problem = why;
    emit changed();
}

void OnceWindow::openSettings()
{
    ferrix::launchApp(QStringLiteral("org.ferrix.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("security/once")});
}

// ---- opening -------------------------------------------------------------------------------------------

// Ending also closes the window, and a closed window means Cancel, or Done (Main.qml): only the first counts
void OnceWindow::over()
{
    m_over = true;
    QCoreApplication::quit();
}

void OnceWindow::stop()
{
    if (m_over) return;
    const bool failed = m_state.value(QStringLiteral("state")).toString() == QLatin1String("failed");
    QProcess::startDetached(QStringLiteral("/usr/bin/ferrix-once"), {failed ? QStringLiteral("done") : QStringLiteral("throw"), s_what});
    over();
}

// ---- gone -----------------------------------------------------------------------------------------------

QString OnceWindow::size(double bytes) const { return QLocale().formattedDataSize(qint64(bytes), bytes < 1e9 ? 0 : 1, QLocale::DataSizeSIFormat); }

QString OnceWindow::time(double seconds) const { return QLocale().toString(QDateTime::fromSecsSinceEpoch(qint64(seconds)).time(), QLocale::ShortFormat); }

void OnceWindow::keep(const QString &name)
{
    QProcess p;
    p.start(QStringLiteral("/usr/bin/ferrix-once"), {QStringLiteral("keep"), s_what, name});
    const bool ok = p.waitForFinished(600000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    m_problem.clear();
    if (ok) m_kept.insert(name, QJsonDocument::fromJson(p.readAllStandardOutput()).object().value(QLatin1String("kept")).toString());
    else m_problem = QString::fromUtf8(p.readAllStandardError()).trimmed().section(u'\n', 0, 0);
    emit changed();
}

void OnceWindow::showKept(const QString &name)
{
    const QString path = m_kept.value(name).toString();
    if (!path.isEmpty()) ferrix::askOpener({QStringLiteral("folder"), QFileInfo(path).path(), path});
}

void OnceWindow::install()
{
    // The Installer, with the file itself: the question, then its own walls, kept in Apps
    ferrix::launchApp(QStringLiteral("org.ferrix.Installer"), {QStringLiteral("--install"), m_state.value(QStringLiteral("file")).toString()});
    done();
}

void OnceWindow::done()
{
    if (m_over) return;
    m_hold.reset();
    QProcess::startDetached(QStringLiteral("/usr/bin/ferrix-once"), {QStringLiteral("done"), s_what});
    over();
}
