// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The window "Get help from a friend", for the one who is helped. The desktop
// started it (zirah-friend --asked) and holds everything: this shows what the
// desktop says (one JSON object a line on a private socket: src/shell/friend.*)
// and passes on what was clicked. In QML: the singleton "Asked".
#include <QElapsedTimer>
#include <QObject>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class AskedApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Asked)
    QML_SINGLETON
    // start: get help, or help a friend?   ask: how did this start?
    // known: make sure it's really them (someone they asked)   stop: this is how scams start (anyone else)
    // sure: the slow way on from stop   how: how the two of you meet
    // making: a code is on its way   code   door: the friend is there   after: they've gone
    // trouble: it didn't work (why)   live: the friend is in; the window is away meanwhile
    Q_PROPERTY(QString page READ page NOTIFY changed)
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    Q_PROPERTY(QString me READ me NOTIFY changed)                 // "Anna"
    Q_PROPERTY(QString friendName READ friendName NOTIFY changed) // "Sam" once they're at the door
    // ---- code ----
    Q_PROPERTY(QString number READ number NOTIFY changed)         // "42"
    Q_PROPERTY(QStringList pictures READ pictures NOTIFY changed) // three ids
    Q_PROPERTY(int left READ left NOTIFY leftChanged)             // seconds
    Q_PROPERTY(int total READ total NOTIFY changed)               // 600
    Q_PROPERTY(bool far READ far NOTIFY changed)                  // it works from another home too
    Q_PROPERTY(bool near READ near NOTIFY changed)                // it works on this network
    Q_PROPERTY(QString farWhy READ farWhy NOTIFY changed)         // if not far: off | refused | unreachable
    Q_PROPERTY(QString site READ site NOTIFY changed)             // "zirah.example/help": the page for a friend without Zirah, or ""
    Q_PROPERTY(bool renewed READ renewed NOTIFY changed)          // making, code: made by itself, as somebody tried the last one wrongly
    Q_PROPERTY(bool risky READ risky NOTIFY changed)              // the code was made the slow way, after the warning: see and point only
    // ---- door ----
    // [{id: 12, title: "Letter to the school", app: "Zirah Office", icon: "…", thumb: "file:///….png" or ""}]
    Q_PROPERTY(QVariantList windows READ windows NOTIFY changed)
    // ---- trouble: wrong | guessing (three wrong tries in a row) | expired | blocked | lost | refused | unreachable | off | rubbish | setup | crashed ----
    Q_PROPERTY(QString why READ why NOTIFY changed)
    // ---- after: {id, name, start, end (seconds since 1970), minutes, used (minutes), changes, files,
    //   spans: [{kind: "point"|"use"|"pause", from, to}]  (0…1 of the visit, in order, without gaps)
    //   marks: [{at (0…1), text}]   rows: [{n, at: "15:04", who: "me"|"friend", text, note, changed, back: can be
    //   changed back, wasBack: has been}]} ----
    Q_PROPERTY(QVariantMap after READ after NOTIFY changed)

public:
    explicit AskedApp(QObject *parent = nullptr);
    ~AskedApp() override;
    static void setSample(const QString &sample) { s_sample = sample; }
    static bool takeSocket();   // the desktop's socket, from the environment; false: not started by it

    QString page() const;
    bool shown() const { return page() != QLatin1String("live"); }
    QString me() const { return m_state.value(QStringLiteral("me")).toString(); }
    QString friendName() const { return m_state.value(QStringLiteral("friend")).toString(); }
    QString number() const { return m_state.value(QStringLiteral("number")).toString(); }
    QStringList pictures() const { return m_state.value(QStringLiteral("pictures")).toStringList(); }
    int left() const { return m_left; }
    int total() const { return qMax(1, m_state.value(QStringLiteral("total"), 600).toInt()); }
    bool far() const { return m_state.value(QStringLiteral("far")).toBool(); }
    bool near() const { return m_state.value(QStringLiteral("near")).toBool(); }
    QString farWhy() const { return m_state.value(QStringLiteral("farWhy")).toString(); }
    QString site() const { return m_state.value(QStringLiteral("site")).toString().section(QStringLiteral("://"), 1); }
    bool renewed() const { return m_state.value(QStringLiteral("renewed")).toBool(); }
    bool risky() const { return m_state.value(QStringLiteral("risky")).toBool(); }
    QVariantList windows() const { return m_state.value(QStringLiteral("windows")).toList(); }
    QString why() const { return m_state.value(QStringLiteral("trouble")).toString(); }
    QVariantMap after() const { return m_state.value(QStringLiteral("after")).toMap(); }

    Q_INVOKABLE void show(const QString &page);     // start, ask, known, stop, sure, how ("" goes back to where one was)
    Q_INVOKABLE void makeCode(bool risky = false);  // risky: the slow way, after the warning
    Q_INVOKABLE void showWords() { emit wordsWanted(); }   // "Who's responsible", over the page
    Q_INVOKABLE void newCode();
    Q_INVOKABLE void copyWords();                   // the code, as words
    Q_INVOKABLE void copyLink();                    // the page for a friend without Zirah, with the code
    Q_INVOKABLE void letIn(const QString &may, bool oneWindow, int window);   // may: see | point | use
    Q_INVOKABLE void sendAway();
    Q_INVOKABLE void lookForWindows();              // fills "windows"
    Q_INVOKABLE void putBack(int row);              // "Change back"
    Q_INVOKABLE void openSecurity();
    Q_INVOKABLE void openSharing();                 // Control Panel › Remote access › Help from a friend
    Q_INVOKABLE void openNetwork();                 // Control Panel › Network
    Q_INVOKABLE void helpAFriend();                 // the other window instead; this one goes when it's there
    Q_INVOKABLE void cancel();                      // and closes the window
    Q_INVOKABLE void close();                       // the window's X, Esc, Done

signals:
    void changed();
    void leftChanged();
    void toast(const QString &words);
    void wordsWanted();                 // "Who's responsible" is to be shown over the page

private:
    void send(const QVariantMap &what);
    void read();
    void sample();
    QVariantMap m_state;
    QString m_page;             // a page of the window's own, over what the desktop says
    bool m_asking = false;      // past the first page: it's help for this person
    bool m_leaving = false;     // the other window is on its way
    int m_left = 0;
    qint64 m_leftAtStart = 0;
    QElapsedTimer m_since;
    QTimer m_tick;
    QByteArray m_in;
    QSocketNotifier *m_heard = nullptr;
    static int s_fd;
    static QString s_sample;
};
