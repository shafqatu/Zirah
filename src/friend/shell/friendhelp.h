// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// A friend helps: the desktop's side (../CONTRACT.md). It makes the code,
// starts the line, the picture of the screen and the window, asks what only
// the person at this computer may answer, draws what the friend points at,
// passes their mouse and keys on while they may, and writes the visit down.
// In QML: the singleton "FriendHelp" (FriendBar, FriendMarks, FriendAsk).
//
// Everything that comes over the line is a stranger's: FriendLine lets only
// our messages through (friendwire.h), and what each may do is decided here,
// by what the person allowed: nothing before "Let Sam in", pointing only with
// "point" or "use", the mouse and keys only with "use", which the compositor
// checks once more (../plugin/hand.hpp).
#include "visits.h"

#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QProcess>
#include <QRectF>
#include <QSet>
#include <QSocketNotifier>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

class FriendLine;
class QJSEngine;
class QQmlEngine;
class WayfireIpc;

class FriendHelp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(FriendHelp)
    QML_SINGLETON
    // "" | ask | making | code | door | live | after | trouble
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool live READ live NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)               // "Sam", or "" before they came
    Q_PROPERTY(QString may READ may NOTIFY changed)                 // see | point | use
    Q_PROPERTY(QString window READ window NOTIFY changed)           // the one window's title; "": the whole screen
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool gone READ gone NOTIFY changed)                  // that window was closed: the friend sees nothing
    Q_PROPERTY(int minutes READ minutes NOTIFY tick)                // so far
    Q_PROPERTY(int useLeft READ useLeft NOTIFY tick)                // seconds
    Q_PROPERTY(bool backNow READ backNow NOTIFY changed)            // they moved their own mouse a moment ago
    Q_PROPERTY(bool shaky READ shaky NOTIFY changed)                // the connection comes and goes
    // The code was made the slow way, after the warning that someone who rang or
    // wrote first is how scams start: the friend may see and point, never more
    Q_PROPERTY(bool risky READ risky NOTIFY changed)
    // The friend asks: "" | use | file
    Q_PROPERTY(QString asks READ asks NOTIFY changed)
    Q_PROPERTY(QVariantMap file READ file NOTIFY changed)           // {name, size (bytes)} while they ask, and {name, percent} while it comes
    // What they drew, on the screen: {pointer: {x, y} or nothing, marks: [{kind: line|ring|note, x, y, w, h, text, points: [x, y, …]}]}
    Q_PROPERTY(bool pointing READ pointing NOTIFY pointerMoved)
    Q_PROPERTY(QPointF pointer READ pointer NOTIFY pointerMoved)
    Q_PROPERTY(QVariantList marks READ marks NOTIFY marksChanged)
    Q_PROPERTY(QString stopKeys READ stopKeys CONSTANT)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit FriendHelp(QObject *parent);
    ~FriendHelp() override;
    static FriendHelp *instance();
    static FriendHelp *create(QQmlEngine *, QJSEngine *);

    QString state() const { return m_state; }
    bool live() const { return m_state == QLatin1String("live"); }
    QString name() const { return m_visit.name; }
    QString may() const { return m_may; }
    QString window() const { return m_visit.window; }
    bool paused() const { return m_paused; }
    bool gone() const { return m_gone; }
    int minutes() const;
    int useLeft() const;
    bool backNow() const { return m_backNow; }
    bool shaky() const { return m_shaky; }
    bool risky() const { return m_risky; }
    QString asks() const { return m_asks; }
    QVariantMap file() const { return m_fileView; }
    bool pointing() const { return m_pointing && live() && !m_paused; }
    QPointF pointer() const { return {m_box.x() + m_pointer.x() * m_box.width(), m_box.y() + m_pointer.y() * m_box.height()}; }   // on the main screen
    QVariantList marks() const;
    QString stopKeys() const;

    /** Search, Help, Control Panel, the professor: "Get help from a friend". */
    Q_INVOKABLE void open();
    Q_INVOKABLE void stop();                 // the red button, the key
    Q_INVOKABLE void pause(bool on);
    Q_INVOKABLE void lendMouse();            // "Let Sam use it"
    Q_INVOKABLE void takeBack();
    Q_INVOKABLE void letPoint();             // after "Only see"
    Q_INVOKABLE void answer(bool yes);       // what the friend asks
    Q_INVOKABLE void sample(const QString &what);   // pictures of the look, without a friend
    Q_INVOKABLE void prints(const QVariantList &jobs);      // PrintJobs.cards, for the visit's record
    /** One change of a visit undone: "" or why not (the window, Security Center). */
    QString putBack(const QString &visit, int row);

signals:
    void changed();
    void tick();
    void pointerMoved();
    void marksChanged();

private:
    struct Mark {
        QString kind;
        int id = 0;
        QList<QPointF> points;      // 0…1 of the picture
        QString text;
    };
    struct Incoming {
        int id = -1;
        QString name, path;
        qint64 size = 0, got = 0;
        std::unique_ptr<QFile> to;
    };

    void setState(const QString &s);
    // The window (askedapp.h)
    void showWindow();
    void closeWindow();
    void readWindow();
    void toWindow(const QVariantMap &o);
    void pushState();
    void fromWindow(const QVariantMap &o);
    void sendWindows(bool withPictures);
    // The code and the line
    void makeCode(bool byItself = false);   // byItself: after a wrong try at the last one
    void startLine();
    void dropLine();
    void told(const QJsonObject &o);
    void said(const QJsonObject &m);
    void over(const QString &why);
    void letIn(const QString &may, int view);
    void writeDown();
    void endVisit(const QString &how);
    // The picture
    void startMirror();
    void stopMirror();
    void readMirror();
    void askArea();
    void readArea(const QJsonObject &r);
    void applyPause();
    // The rest
    void cover(bool on, const std::function<void(bool)> &then = {});
    void protect(const QString &appId, bool on, const std::function<void(bool)> &then = {});
    void coverPanels();
    void bindKey(bool on);
    void setMay(const QString &may, int seconds = 0);
    void endUse(const QString &why);
    void clearMarks(bool tell);
    void addMark(const Mark &m, bool more);
    void askFor(const QString &what);
    void fileAsked(const QJsonObject &m);
    void fileBytes(const QByteArray &piece);
    void fileEnded(bool whole);
    void watchChanges(bool on);
    void lookForChanges();
    void lookForWindows();
    QMap<QString, QString> settingsNow() const;
    bool friendActive() const;
    qint64 now() const;

    WayfireIpc *m_ipc;
    QString m_state;
    QString m_trouble;
    // the window
    int m_fd = -1;
    QPointer<QProcess> m_window;
    QSocketNotifier *m_heard = nullptr;
    QByteArray m_windowIn;
    QVariantList m_windowsList;
    // the code
    FriendLine *m_line = nullptr;
    QStringList m_pictures;
    QString m_number, m_farWhy;
    bool m_far = false, m_near = false, m_linked = false;
    QElapsedTimer m_codeAge;
    int m_spoiled = 0;              // codes tried wrongly in a row
    bool m_renewed = false;         // this one was made by itself, after a wrong try
    bool m_risky = false;           // made after the warning (someone rang or wrote first): no mouse, no files
    QTimer m_later;                 // the line of a code that waits its turn
    QList<qint64> m_lineStarts;     // when the last lines started (ms)
    // the visit
    friendhelp::Visit m_visit;
    QString m_may, m_base;          // base: what they may when they don't use it
    int m_view = 0;
    bool m_paused = false, m_gone = false, m_backNow = false, m_shaky = false, m_saidHello = false;
    QElapsedTimer m_useSince, m_lastAsked, m_lastKeyFrame, m_lastInput;
    QString m_asks;
    QVariantMap m_fileView;
    Incoming m_file;
    QTimer m_tick, m_area, m_askTimer, m_marksTimer, m_backTimer, m_saveTimer;
    QRectF m_box;                   // what's shown, on the main screen
    QString m_covered, m_size;      // as said last
    // the picture
    QPointer<QProcess> m_mirror;
    QByteArray m_mirrorIn;
    bool m_mirrorPaused = false, m_areaAsked = false;
    int m_mirrorFails = 0;
    // pointing
    bool m_pointing = false;
    QPointF m_pointer;
    QList<Mark> m_marks;
    // watching what changes
    QMap<QString, QString> m_settings;
    QSet<int> m_seenWindows, m_seenPrints;
    // covering
    bool m_covering = false, m_panelsCovered = false;
    qint64 m_bindingId = 0;
    bool m_wantKey = false;
};
