#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Search by meaning's half of zirah-aid (docs/design.md, "Search by
// meaning"), on the system bus beside the professor's AI: object
// /org/zirah/AI/Meaning, interface org.zirah.AI.Meaning1. Neither needs the
// other: their switches, files and engines are apart.
//
// It fetches the one model (meaning-model.json, sealed: from where, how big,
// its SHA-256), starts and stops the engine that runs it
// (zirah-ai-meaning.service: the same walls as the professor's, and no
// graphics chip), and passes texts and small pictures in and their numbers
// out. It keeps nothing and writes nothing down: whose words they were and
// what they meant stays with the person's own search (zirah-search).
//
//   Status() → s            {words: {here, bytes}, pictures: {here, bytes}, state, why, needs,
//                           done, total, perSecond, engine, version}
//   Get(b pictures)         fetch the words part, and the pictures part after it
//   Cancel()                stop fetching, and throw away what's half here
//   Remove(s what)          "pictures" or "all": an administrator's password
//   Warm()                  the search box opened: have it ready
//   Rest()                  the person is back: reading files stops, now
//   Embed(s json) → s       {items: [text | {jpeg, words}], hurry} → {numbers: [base64 of
//                           256 little-endian floats, "" for one it couldn't take]}
//   Changed()               (signal)
//
// Who may: polkit's org.zirah.ai.use, the person at the computer.
#include "embedclient.h"
#include "fetcher.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QTimer>

namespace zirah::meaning
{
class MeaningService : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.AI.Meaning1")
  public:
    explicit MeaningService(QObject *parent = nullptr);
    /** On the bus, beside the AI service (which owns the name) */
    bool start();
    void stop();
    /** A download waits for the next start-up: zirah-aid keeps its wake-up mark */
    static bool waiting();

  public slots:
    QString Status();
    void Get(bool pictures);
    void Cancel();
    void Remove(const QString &what);
    void Warm();
    void Rest();
    QString Embed(const QString &request);

  signals:
    void Changed();

  private:
    struct Job
    {
        QJsonArray items;
        bool hurry = false, eyes = false;
        std::function<void(const QString &why, const QString &json)> then;
        QElapsedTimer since;
        int tries = 0;
    };
    PinnedFile file(const char *part) const;
    void allowed(const QString &action, bool ask, const std::function<void(QDBusConnection, QDBusMessage)> &yes);
    void run();
    void give(const Job &job, const QList<QList<float>> &numbers);
    void oneByOne(Job job);
    void startEngine(bool eyes);
    void pollStart();
    void stopEngine();
    void failAll(const QString &why);
    bool room(bool eyes, bool hurry) const;
    QString engineState() const;

    QJsonObject m_model;
    Fetcher m_fetcher;
    EmbedClient m_engine;
    QList<Job> m_jobs;         // hurried ones first; the first runs
    bool m_running = false;    // the first one is with the engine
    enum { Asleep, Starting, Ready } m_phase = Asleep;
    bool m_eyes = false;       // started with the pictures part
    QElapsedTimer m_startClock;
    QTimer m_startPoll, m_idle;
    QString m_broken;          // why the last start failed, until the next try
};
}
