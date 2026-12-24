#pragma once
// Sign-ins coming back to Linux boxes (0.9.7, the board "Doors for Linux
// boxes"): what zirah-box-doors (src/lockers/boxdoors.cpp) has open now and
// what it asks. Never starts it: when it isn't running nothing is open.
//
//   ports  a return port: an app in a box opened a sign-in page whose return
//          address is on localhost, so the person's browser can reach that
//          port in that box for 5 minutes at most. The top bar's light
//          (SignInLight.qml) counts down; its card (SignInPanel.qml) says
//          where to and closes it.
//   cards  "which": a link of a box app's own kind (quillmate://) and two
//          boxes could take it (BoxLinkAsk.qml, centred, asks);
//          "sent": where such a link went (BoxLinkCard.qml, with the other
//          cards top right).
#include <QDBusServiceWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class SignIns : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SignIns)
    QML_SINGLETON
    // [{ id, box, letter, hue, port, host, app, opened, until, back }] (times in ms)
    Q_PROPERTY(QVariantList ports READ ports NOTIFY changed)
    // [{ id, kind: "which" | "sent", … }]: which: shown, scheme, app, reason ("none", "both"),
    // boxes: [{ box, app, letter, hue, system }]; sent: app, box, letter, hue, system, scheme
    Q_PROPERTY(QVariantList cards READ cards NOTIFY changed)
    Q_PROPERTY(QVariantMap which READ which NOTIFY changed)
    // ms since 1970, every second while a port is open
    Q_PROPERTY(qint64 now READ now NOTIFY nowChanged)

  public:
    explicit SignIns(QObject *parent = nullptr);
    static SignIns *instance();
    static SignIns *create(QQmlEngine *, QJSEngine *);

    QVariantList ports() const { return m_ports; }
    QVariantList cards() const { return m_cards; }
    QVariantMap which() const;
    qint64 now() const { return m_now; }

    // A box's name as Lockers shows it ("debian-apps" is "Debian apps")
    Q_INVOKABLE QString title(const QString &box) const;
    Q_INVOKABLE void closePort(const QString &id);
    // The question's answer: the box, or "" for "Don't open it"
    Q_INVOKABLE void answer(const QString &card, const QString &box);
    // (pictures of the shell: a port, a question and a notice, made up)
    Q_INVOKABLE void picture(const QString &what);

  signals:
    void changed();
    void nowChanged();

  private slots:
    void look();

  private:
    void setState(const QString &json);
    QDBusServiceWatcher m_watcher;
    QVariantList m_ports, m_cards;
    QTimer m_tick;
    qint64 m_now = 0;
    bool m_picture = false;
};
