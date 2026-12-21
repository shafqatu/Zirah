#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Is the person away from the keyboard and mouse? swayidle, which already
// locks the screen, asks Wayfire (a film playing counts as being there). Runs
// only while there's something to read.
#include <QObject>
#include <QProcess>

namespace zirah::meaning
{
class Away : public QObject
{
    Q_OBJECT
  public:
    explicit Away(int seconds, QObject *parent = nullptr) : QObject(parent), m_seconds(seconds) {}
    ~Away() override { watch(false); }
    void watch(bool on);
    bool away() const { return m_away; }

  signals:
    void changed(bool away);

  private:
    void set(bool away);
    int m_seconds;
    bool m_away = false;
    QProcess *m_proc = nullptr;
};
}
