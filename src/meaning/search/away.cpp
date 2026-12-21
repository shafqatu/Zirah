// SPDX-License-Identifier: GPL-3.0-or-later
#include "away.h"

#include <QTimer>

namespace zirah::meaning
{
void Away::set(bool away)
{
    if (away == m_away) return;
    m_away = away;
    emit changed(away);
}

void Away::watch(bool on)
{
    if (!on) {
        if (QProcess *p = std::exchange(m_proc, nullptr)) {
            p->disconnect(this);
            p->terminate();
            if (!p->waitForFinished(1000)) p->kill();
            delete p;
        }
        m_away = false;
        return;
    }
    if (m_proc) return;
    m_proc = new QProcess(this);
    m_proc->setStandardErrorFile(QProcess::nullDevice());
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this] {
        const QList<QByteArray> lines = m_proc->readAllStandardOutput().split('\n');
        for (const QByteArray &l : lines)
            if (!l.trimmed().isEmpty()) set(l.trimmed() == "away");
    });
    connect(m_proc, &QProcess::finished, this, [this] {
        // No desktop to ask (it isn't there yet, or the person signed out): nobody's called away
        m_proc->deleteLater();
        m_proc = nullptr;
        set(false);
        QTimer::singleShot(60 * 1000, this, [this] { emit changed(m_away); });
    });
    // (-C: not the settings that lock the screen)
    m_proc->start(QStringLiteral("swayidle"), {QStringLiteral("-w"), QStringLiteral("-C"), QStringLiteral("/dev/null"), QStringLiteral("timeout"), QString::number(m_seconds),
                                               QStringLiteral("echo away"), QStringLiteral("resume"), QStringLiteral("echo back")});
}
}
