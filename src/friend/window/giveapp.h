// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The window "Help a friend", for the one who helps (zirah-friend --give): the
// code they typed, the line to the other computer (../line.h), and their
// screen. The picture itself is the item FriendPicture (friendpicture.h). In
// QML: the singleton "Give".
#include "friendpicture.h"
#include "line.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>


class GiveApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Give)
    QML_SINGLETON
    // type: the code   looking: on the way   door: there, they decide   screen   over: why
    Q_PROPERTY(QString page READ page NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)           // the one who is helped, once known
    Q_PROPERTY(QString me READ me WRITE setMe NOTIFY changed)   // what they'll read: "Sam"
    // ---- type ----
    Q_PROPERTY(QString number READ number WRITE setNumber NOTIFY codeChanged)
    Q_PROPERTY(QStringList pictures READ pictures NOTIFY codeChanged)   // ids so far, at most three
    Q_PROPERTY(bool whole READ whole NOTIFY codeChanged)                // number and three pictures
    // ---- over: nobody | used | wrong | blocked | lost | bye | refused | unreachable | off | rubbish | setup | crashed | sent-away | left ----
    Q_PROPERTY(QString why READ why NOTIFY changed)
    // ---- screen ----
    Q_PROPERTY(QString may READ may NOTIFY changed)             // see | point | use
    Q_PROPERTY(int useLeft READ useLeft NOTIFY useLeftChanged)  // seconds of "use"
    Q_PROPERTY(bool asking READ asking NOTIFY changed)          // "Ask to use it" waits for its answer
    Q_PROPERTY(bool paused READ paused NOTIFY changed)          // they paused
    Q_PROPERTY(bool shaky READ shaky NOTIFY changed)            // the line is slow just now
    Q_PROPERTY(QVariantList covered READ covered NOTIFY changed)   // [{x, y, w, h}] 0…1 of the picture
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY changed)   // point | draw | note
    // What's on their screen from here: [{id, kind: ring|note|line, x, y, text, points: [x, y, …]}] 0…1
    Q_PROPERTY(QVariantList marks READ marks NOTIFY marksChanged)
    Q_PROPERTY(QVariantMap sending READ sending NOTIFY sendingChanged)   // {} or {name, state: asking|going|done|no, part: 0…1}

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit GiveApp(QObject *parent);
    static GiveApp *create(QQmlEngine *, QJSEngine *);
    static GiveApp *instance();
    static void setSample(const QString &sample) { s_sample = sample; }

    QString page() const { return m_page; }
    QString name() const { return m_name; }
    QString me() const { return m_me; }
    void setMe(const QString &name);
    QString number() const { return m_number; }
    void setNumber(const QString &number);
    QStringList pictures() const { return m_pictures; }
    bool whole() const { return !m_number.isEmpty() && m_pictures.size() == 3; }
    QString why() const { return m_why; }
    QString may() const { return m_may; }
    int useLeft() const { return m_useLeft; }
    bool asking() const { return m_asking; }
    bool paused() const { return m_paused; }
    bool shaky() const { return m_shaky; }
    QVariantList covered() const { return m_covered; }
    QString tool() const { return m_tool; }
    void setTool(const QString &tool);
    QVariantList marks() const { return m_marks; }
    QVariantMap sending() const { return m_sending; }

    Q_INVOKABLE void addPicture(const QString &id);
    Q_INVOKABLE void dropPicture(int at);           // and those after it stay
    Q_INVOKABLE bool typed(const QString &words);   // a whole code pasted or typed ("42 teapot lantern anchor"); false: it isn't one
    Q_INVOKABLE void askToComeIn();
    Q_INVOKABLE void tryAgain();                    // back to "type", empty
    Q_INVOKABLE void askToUse();
    Q_INVOKABLE void giveBack();                    // no longer, thanks
    Q_INVOKABLE void note(double x, double y, const QString &text);
    Q_INVOKABLE void clearMarks();
    Q_INVOKABLE void chooseFile();                  // the desktop's file picker, then sends it
    Q_INVOKABLE void sendFile(const QString &path); // (dropped on the window)
    Q_INVOKABLE void stopFile();
    Q_INVOKABLE void leave();
    Q_INVOKABLE void close();
    Q_INVOKABLE void back();        // to the app's first page, which is the desktop's window

    // For the picture item
    void say(const QJsonObject &message);
    int nextId() { return ++m_id; }
    void addMark(const QVariantMap &mark);
    void setPicture(FriendPicture *item) { m_item = item; }

signals:
    void changed();
    void codeChanged();
    void useLeftChanged();
    void marksChanged();
    void sendingChanged();
    void toast(const QString &words);

public slots:
    void onPortalResponse(uint response, const QVariantMap &results);

private:
    void setPage(const QString &page);
    void told(const QJsonObject &o);
    void said(const QJsonObject &m);
    void over(const QString &why);
    void feed();
    void sample();

    QString m_page = QStringLiteral("type"), m_name, m_me, m_number, m_why, m_may = QStringLiteral("see"), m_tool = QStringLiteral("point");
    QStringList m_pictures;
    bool m_asking = false, m_paused = false, m_shaky = false, m_in = false;
    QVariantList m_covered, m_marks;
    QVariantMap m_sending;
    int m_useLeft = 0, m_id = 0;
    QElapsedTimer m_useSince;
    int m_useLength = 0;
    QTimer m_tick, m_feed;
    FriendLine *m_line = nullptr;
    QList<qint64> m_lineStarts;     // when the last lines started, or start (ms)
    static constexpr int kLines = 3, kLinesMs = 10500;
    bool m_leaving = false;         // the other window is on its way
    QPointer<FriendPicture> m_item;
    QFile m_file;
    int m_fileId = 0;
    static QString s_sample;
};
