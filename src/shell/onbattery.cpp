// SPDX-License-Identifier: GPL-3.0-or-later
#include "onbattery.h"

#include "sessionsettings.h"
#include "shell.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{
// {before, dimmed}: there while the screen is darker because of the battery.
// Kept on disk: after a restart on battery the computer comes back with the
// darker screen, which mustn't be taken for your own choice and dimmed again.
QString dimFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/battery-screen.json");
}
}

OnBattery::OnBattery(ShellController *shell, SessionSettings *session) : QObject(shell), m_shell(shell), m_session(session)
{
    m_settle.setSingleShot(true);
    connect(&m_settle, &QTimer::timeout, this, &OnBattery::settle);
    connect(m_session, &SessionSettings::powerChanged, this, &OnBattery::choiceChanged);
}

bool OnBattery::plain() const { return m_on && m_session->power(QStringLiteral("batteryPlain")) == 1; }
bool OnBattery::calm() const { return m_on && m_session->power(QStringLiteral("batteryHz")) == 1; }

void OnBattery::read(const QVariantMap &battery)
{
    m_present = battery.value(QStringLiteral("present")).toBool();
    const bool on = m_present && battery.value(QStringLiteral("onBattery")).toBool();
    if (!m_known) {
        // The desktop has just started: no waiting
        m_known = true;
        m_want = on;
        settle();
    } else if (on != m_want) {
        m_want = on;
        if (m_want == m_on) m_settle.stop();
        else m_settle.start(m_want ? 3000 : 1000);
    }
    if (m_present) checkMode(battery.value(QStringLiteral("percent")).toInt());
    checkFullScreen();
}

void OnBattery::settle()
{
    const bool was = m_on;
    m_on = m_want;
    if (m_present) dim(m_on && m_session->power(QStringLiteral("batteryDim")) == 1);
    checkFullScreen();
    if (was != m_on) emit changed();
}

void OnBattery::setFullScreen(bool any)
{
    if (any == m_fullScreen) return;
    m_fullScreen = any;
    checkFullScreen();
}

// What the helper keeps against what is so: on battery with a window full
// screen. Asked at once when that changes; if it stays wrong (another person
// at the computer, no helper), again at each battery reading, less and less often.
// Also at the desktop's start, which puts right what a desktop that's gone left.
void OnBattery::checkFullScreen()
{
    if (!m_known) return;
    const bool want = m_present && m_on && m_fullScreen;
    if (want == QFileInfo::exists(QStringLiteral("/run/zirah/power-full-screen"))) { m_fullAsks = 0; return; }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (want != m_fullAskedFor) m_fullAsks = 0;
    else if (m_fullAsks && now - m_fullAskedAt < qint64(10) << qMin(m_fullAsks - 1, 6)) return;
    m_fullAskedFor = want;
    m_fullAskedAt = now;
    ++m_fullAsks;
    powerHelper({QStringLiteral("on-battery"), QStringLiteral("full-screen"), want ? QStringLiteral("on") : QStringLiteral("off")});
    // A window out of full screen again before the helper was done: looked at once more
    QTimer::singleShot(3000, this, &OnBattery::checkFullScreen);
}

void OnBattery::choiceChanged(const QString &key)
{
    if (!m_on || !key.startsWith(QLatin1String("battery"))) return;
    if (key == QLatin1String("batteryDim")) dim(m_session->power(key) == 1);
    else emit changed();
}

void OnBattery::dim(bool on)
{
    if (!m_shell->brightness().value(QStringLiteral("present")).toBool()) return;
    const int now = m_shell->brightness().value(QStringLiteral("percent")).toInt();
    QFile f(dimFile());
    const bool there = f.open(QIODevice::ReadOnly);
    const QJsonObject kept = there ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    f.close();
    if (on) {
        if (there) return;                       // since an earlier start
        const int to = dimmed(now);
        if (to == now) return;
        QDir().mkpath(QFileInfo(f).path());
        QSaveFile out(dimFile());
        if (!out.open(QIODevice::WriteOnly)) return;
        out.write(QJsonDocument(QJsonObject{{QStringLiteral("before"), now}, {QStringLiteral("dimmed"), to}}).toJson(QJsonDocument::Compact));
        if (out.commit()) m_shell->setBrightness(to);
    } else if (there) {
        QFile::remove(dimFile());
        // Changed by hand meanwhile: that stands
        const int before = kept.value(QLatin1String("before")).toInt();
        if (before > 0 && qAbs(now - kept.value(QLatin1String("dimmed")).toInt()) <= 2) m_shell->setBrightness(before);
    }
}

void OnBattery::checkMode(int percent)
{
    QFile f(QStringLiteral("/run/zirah/power"));
    bool battery = false, low = false;
    int at = 20;
    const bool there = f.open(QIODevice::ReadOnly);
    if (there)
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (line.startsWith("on-battery=")) battery = line.mid(11).trimmed() == "1";
            if (line.startsWith("low=")) low = line.mid(4).trimmed() == "1";
            if (line.startsWith("saver-at=")) at = line.mid(9).trimmed().toInt();
        }
    const bool fits = there && battery == m_want && (!m_want || (at > 0 && percent <= at ? low : !low || percent <= at + 3));
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (fits) { m_wrongSince = 0; m_asks = 0; return; }
    // The udev rule does it within moments when the charger comes or goes:
    // only what's still wrong a little later is asked for, and less and less
    // often if it stays so (another person at the computer, no helper)
    if (!m_wrongSince) {
        m_wrongSince = now;
        QTimer::singleShot(2500, this, [this] { read(m_shell->battery()); });
        return;
    }
    if (now - m_wrongSince < 2 || now - m_askedAt < qint64(60) << qMin(m_asks, 6)) return;
    m_askedAt = now;
    ++m_asks;
    powerHelper({QStringLiteral("on-battery"), QStringLiteral("refresh")});
}

void powerHelper(const QStringList &args)
{
    auto *p = new QProcess(qApp);
    QObject::connect(p, &QProcess::finished, p, [p, args](int code, QProcess::ExitStatus) {
        if (code != 0) qWarning().noquote() << "zirah-shell: power:" << args.join(u' ') << QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) p->deleteLater(); });
    p->start(QStringLiteral("pkexec"), QStringList{QStringLiteral("/usr/libexec/zirah/zirah-power-helper")} + args);
}
