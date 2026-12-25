#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The sign-in screen rests when nobody is at it, as the desktop does (0.9.9;
// docs/design.md, "Less power and less memory", option 1). Untouched for a
// minute it goes darker; then the screen turns off: after 2 minutes on
// battery, 10 plugged in or on a computer without a battery; then a laptop
// sleeps: after 15 minutes on battery, 60 plugged in. These are the desktop's
// own first settings (src/shell/sessionsettings.cpp, powerValue): nobody has
// chosen anything here. A key, the pointer, a touch, an alarm ringing or the
// computer waking up brings it back.
//
// Until 0.9.9 a laptop left at the sign-in screen kept its screen lit and
// drawing 30–42 frames a second until the battery was flat: cage, the
// sign-in screen's compositor, has no screen off of its own. Zirah's cage
// takes wlroots' output power protocol (mkosi/cage/, docs/hand-made.md), and
// wlopm, which is in the image anyway, asks it.
//
// Exposed to QML as the singleton "Rest".
#include "kernelnews.h"

#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>

class GreeterRest : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Rest)
    QML_SINGLETON
    // Darker: the screen's picture under a veil (Main.qml)
    Q_PROPERTY(bool dark READ dark NOTIFY changed)
    // The screen is off
    Q_PROPERTY(bool off READ off NOTIFY changed)

public:
    explicit GreeterRest(QObject *parent = nullptr);
    bool dark() const { return m_dark; }
    bool off() const { return m_off; }
    /** Someone is here (or should be: an alarm rings). */
    Q_INVOKABLE void wake();

    static constexpr int kDarkSeconds = 60;

signals:
    void changed();
    /** Back from dark or off: the crest may flash again. */
    void woke();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void prepareForSleep(bool going);

private:
    void plan();
    void step();
    void screen(bool on);
    int offAfter() const;
    int sleepAfter() const;

    QElapsedTimer m_since;        // since the last touch; doesn't count time asleep
    QTimer m_next;
    zirah::KernelNews m_news;
    bool m_dark = false, m_off = false, m_slept = false;
    bool m_hasBattery = false, m_onBattery = false;
    bool m_swallowRelease = false;
};
