// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctorapp.h"
#include "checkup.h"
#include "findings.h"
#include "opener.h"
#include "shop.h"
#include "thiscomputer.h"
#include "viruscheck.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QMetaObject>
#include <QStandardPaths>

static DoctorApp *g_app = nullptr;

namespace
{
const QStringList kPages{QStringLiteral("checkup"), QStringLiteral("monthly"), QStringLiteral("speed"), QStringLiteral("startup"),
                         QStringLiteral("space"), QStringLiteral("copies"), QStringLiteral("temps"), QStringLiteral("safety"),
                         QStringLiteral("repair"), QStringLiteral("health"), QStringLiteral("net"), QStringLiteral("log"),
                         // A repair shop's own (shop.h): only while the computer is lent to one
                         QStringLiteral("hardware"), QStringLiteral("drivers"), QStringLiteral("firmware"),
                         // "Will Zirah work on this computer?" (board PcCheck)
                         QStringLiteral("computer")};
}

DoctorApp::DoctorApp(QObject *parent) : QObject(parent)
{
    m_toastGoes.setSingleShot(true);
    m_toastGoes.setInterval(6000);
    connect(&m_toastGoes, &QTimer::timeout, this, [this] { m_toast.clear(); emit toastChanged(); });
}

DoctorApp *DoctorApp::instance()
{
    if (!g_app) g_app = new DoctorApp(qApp);
    QJSEngine::setObjectOwnership(g_app, QJSEngine::CppOwnership);
    return g_app;
}

void DoctorApp::start(const QStringList &args)
{
    // A repair shop's Doctor opens on its tests
    RepairShop *shop = RepairShop::instance();
    if (shop->on() && m_page == QLatin1String("checkup") && !args.contains(QStringLiteral("--page"))) go(shop->firstPage());
    // Trying Zirah from the install stick: the check-up of a computer that isn't Zirah's yet is the check of it
    if (ThisComputer::instance()->stick() && m_page == QLatin1String("checkup") && !args.contains(QStringLiteral("--page"))) go(QStringLiteral("computer"));
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == QLatin1String("--page") && i + 1 < args.size()) go(args.at(++i));
        else if (a == QLatin1String("--check-up")) { go(QStringLiteral("checkup")); Checkup::instance()->start(); }
        else if (a == QLatin1String("--results")) { go(QStringLiteral("checkup")); Checkup::instance()->setShowing(true); }
        else if (a == QLatin1String("--check") || a == QLatin1String("--resume")) {
            go(QStringLiteral("computer"));
            if (ThisComputer::instance()->state() == QLatin1String("idle")) ThisComputer::instance()->start(a == QLatin1String("--resume"));
        }
    }
}

void DoctorApp::Show(const QStringList &args, const QString &token)
{
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toLatin1());
    start(args);
    emit show();
}

bool DoctorApp::virusAddon() const { return zirah::viruses::engineHere(); }

void DoctorApp::setNamesHidden(bool on)
{
    if (m_hidden == on) return;
    m_hidden = on;
    emit namesHiddenChanged();
}

void DoctorApp::go(const QString &page)
{
    if (!kPages.contains(page) || page == m_page || !RepairShop::instance()->allows(page)) return;
    m_page = page;
    emit pageChanged();
}

void DoctorApp::run(const QString &action)
{
    const QString kind = action.section(u':', 0, 0), rest = action.section(u':', 1);
    if (kind == QLatin1String("go")) {
        go(rest);
    } else if (kind == QLatin1String("app")) {
        const QStringList w = rest.split(u' ', Qt::SkipEmptyParts);
        if (!w.isEmpty()) openApp(w.first(), w.mid(1));
    } else if (kind == QLatin1String("cp")) {
        openSettings(rest);
    } else if (kind == QLatin1String("do")) {
        QObject *engine = m_areas.value(rest.section(u':', 0, 0));
        if (engine) QMetaObject::invokeMethod(engine, "act", Q_ARG(QString, rest.section(u':', 1)));
    }
}

void DoctorApp::openApp(const QString &id, const QStringList &args)
{
    if (!zirah::launchApp(id, args)) say(tr("That app isn’t here."));
}

void DoctorApp::openSettings(const QString &page)
{
    zirah::launchApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), page});
}

void DoctorApp::openFolder(const QString &path)
{
    zirah::launchApp(QStringLiteral("org.zirah.Files"), {path});
}

void DoctorApp::showInFiles(const QString &path)
{
    // Files opens a file's folder with the file picked, as Disks asks it to
    zirah::launchApp(QStringLiteral("org.zirah.Files"), {path});
}

void DoctorApp::shareWithFriend()
{
    setNamesHidden(true);
    openApp(QStringLiteral("org.zirah.Friend"));
}

void DoctorApp::say(const QString &text)
{
    m_toast = text;
    emit toastChanged();
    m_toastGoes.start();
}

QString DoctorApp::size(qint64 bytes) const { return doctor::size(bytes); }

QString DoctorApp::day(qint64 epoch) const
{
    if (epoch <= 0) return {};
    const QDate d = QDateTime::fromSecsSinceEpoch(epoch).date(), today = QDate::currentDate();
    if (d == today) return tr("Today");
    if (d == today.addDays(-1)) return tr("Yesterday");
    return QLocale().toString(d, d.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

QString DoctorApp::where(const QString &path) const
{
    const QString home = QDir::homePath();
    QString shown = path;
    if (shown == home) shown = QStringLiteral("~");
    else if (shown.startsWith(home + u'/')) shown = QStringLiteral("~") + shown.mid(home.size());
    if (!m_hidden) return shown;
    // Only the first folder: "Pictures", "Downloads"
    const QStringList parts = shown.split(u'/', Qt::SkipEmptyParts);
    return parts.size() >= 2 && parts.first() == QLatin1String("~") ? parts.at(1) : tr("a folder");
}

QString DoctorApp::nameOf(const QString &path) const
{
    const QFileInfo fi(path);
    if (!m_hidden) return fi.fileName();
    const QString kind = fi.suffix().toLower();
    if (QStringList{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("heic"), QStringLiteral("webp"), QStringLiteral("gif")}.contains(kind))
        return tr("A picture");
    if (QStringList{QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"), QStringLiteral("webm")}.contains(kind)) return tr("A video");
    if (QStringList{QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"), QStringLiteral("opus"), QStringLiteral("m4a")}.contains(kind)) return tr("A piece of music");
    if (fi.isDir()) return tr("A folder");
    return tr("A file");
}
