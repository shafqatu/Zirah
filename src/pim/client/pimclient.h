#pragma once
// The apps' side of zirah-pim's socket (wire.h): Zirah Calendar, Zirah
// Contacts, Control Panel › Accounts, the shell (today, the next-event pill,
// reminders) and Nearby Share on the full socket; Mail on its narrow one.
//
// It connects by itself, and again whenever the service restarts. Requests
// made while it isn't connected wait (30 seconds at most) and then answer
// {"error": …}. From QML:
//
//   Pim.ask("occurrences", {from: a, to: b}, function (r) { … r.occurrences … })
//   Image { source: "image://pim/" + person.uid }      (PimPhotos: a card's picture;
//                                                       add "?v&round", "&mono", "&muted" for the theme's look)
//   Connections { target: Pim; function onChanged(what) { … } }
//
// The questions and their answers are listed in src/pim/service/service.cpp
// (handle() and handleMail()); the shapes of the common ones:
//
//   occurrence  {key, uid, calendar, color, calendarName, recurrenceId, start, end (seconds),
//                allDay, startDate, endDate ("yyyy-MM-dd", the day after the last), recurring,
//                moved, summary, location, status, link, readOnly, kind (event|holiday|birthday),
//                people, organizer, alarms [minutes], myStatus?, turns?, person?, expected?}
//   calendar    {id, account, group, groupWords, accountKind, email, name, color, description,
//                readOnly, enabled, source (local|dav|graph|webcal|holidays|birthdays), count}
//   person      {uid, name, org, email, phone, book, bookName, bookColor, favourite, hasPhoto,
//                initials, tint, birthday, letter, sortKey, linked?, encrypted, nextBirthday?,
//                birthdayIn?, turns?}
//   account     {id, kind, email, label, status (idle|syncing|ok|needs|error|local), problem,
//                synced, mail {present, on, possible}, calendar {on, possible, count},
//                contacts {on, possible, count}, server, username, pinned, scheduling}
#include <QHash>
#include <QJSValue>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class PimClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)

  public:
    enum Door { Full, MailDoor };
    /** `watch`: ask for pushes (changes, reminders). */
    explicit PimClient(Door door = Full, bool watch = true, QObject *parent = nullptr);
    ~PimClient() override;

    bool connected() const { return m_socket.state() == QLocalSocket::ConnectedState && m_ready; }

    using Answer = std::function<void(const QJsonObject &)>;
    /** From C++. */
    void ask(const QString &op, const QJsonObject &args, Answer answer);
    /** From QML: the callback gets the answer as a plain object. */
    Q_INVOKABLE void ask(const QString &op, const QVariantMap &args = {}, const QJSValue &callback = QJSValue());
    /** A file's text, for import (read here: the service can't see the person's files). 32 MB at most. */
    Q_INVOKABLE QString readText(const QString &pathOrUrl) const;
    /** Write text to a file the person picked (export). "" or the problem in words. */
    Q_INVOKABLE QString writeText(const QString &pathOrUrl, const QString &text) const;
    /** A picture file as base64 (for a contact's picture), "" if it isn't one. */
    Q_INVOKABLE QString readPicture(const QString &pathOrUrl) const;

  signals:
    void connectedChanged();
    /** Something changed: accounts, calendars, events, contacts, today, settings. */
    void changed(const QString &what);
    /** A reminder is due (the shell shows it). */
    void reminder(const QVariantMap &note);

  private:
    void connectNow();
    void onReady();
    void send(const QJsonObject &o);
    void onFrame(const QJsonObject &o);
    void failAll(const QString &why);
    Door m_door;
    bool m_watch;
    bool m_ready = false;
    QLocalSocket m_socket;
    QByteArray m_buffer;
    QTimer m_retry;
    qint64 m_nextId = 1;
    struct Waiting
    {
        Answer answer;
        qint64 since = 0;
        QJsonObject request;   // kept until sent
        bool sent = false;
    };
    QHash<qint64, Waiting> m_waiting;
    QTimer m_expire;
};

/** Pictures of contacts for QML: image://pim/<card uid> (registered as "pim"). */
#include <QQuickImageProvider>
class PimPhotos : public QQuickImageProvider
{
  public:
    PimPhotos();
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;
};

/**
 * A contact's picture in the theme's look: a square from the middle, cut to a
 * circle (round), one bit dithered (mono) or with less colour (muted).
 * image://pim/<uid>?<version>&round&mono asks for the same.
 */
QImage dressPhoto(const QImage &source, bool round, bool mono, bool muted);

/** Register `Pim` (a PimClient) and the pictures with an app's engine. */
class QQmlEngine;
PimClient *registerPim(QQmlEngine &engine, bool watch = true);
