#pragma once
// zirah-aid: Zirah's AI service, on the system bus as org.zirah.AI
// (/org/zirah/AI, interface org.zirah.AI1). docs/design.md, "Built-in AI".
//
// It keeps the assistant's switches, Zirah's list of models
// (/usr/share/zirah/ai/models.json, sealed), downloads and checks model files
// into /var/lib/zirah-ai/models, starts and stops the engine (Debian's
// llama-server in zirah-ai-engine.service or zirah-ai-engine-gpu.service,
// walled off: no network, a throwaway user, only its model to read), and
// passes people's questions to it over its unix socket. It never runs model
// code itself, and the engine never sees anything but what is asked here.
//
// Who may do what is polkit's (org.zirah.ai.policy): the person at the
// computer turns it on (an administrator at Strict), downloads listed models,
// switches and asks; removing a model and reading everyone's log ask for an
// administrator's password.
//
// Answers stream back to the asker only (targeted signals Token, Done,
// Failed, and Thinking when the chat window asked for Think it through),
// never to everyone on the bus. The chat window's wishes (style, about,
// project, think, creativity, answerIn) and its names for conversations
// (purpose "title") are in wishes.h. The log (/var/lib/zirah-ai/log,
// 30 days, root only) keeps who asked from where, what kind of thing was
// handed and how big, which model answered, and which suggestion was used:
// never the words.
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

#include "pace.h"
#include "trouble.h"

class Engine;
class Painter;
namespace aicalc { class Client; }
class QCryptographicHash;
class QNetworkReply;

class AiService : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.AI1")

public:
    explicit AiService(QObject *parent = nullptr);
    bool start();
    void stop();

public slots:
    // Everything Control Panel, Welcome, the shell and Ask Professor show, as one
    // JSON object (keys in docs/design.md); anyone may read it
    QString Status();
    // On or off for this computer (off stops the engine and keeps the models)
    void SetOn(bool on);
    // A listed model: download it (resumes a stopped download), or stop
    void Download(const QString &id);
    void CancelDownload();
    // The model everyone's questions go to
    void Use(const QString &id);
    // An administrator's password; not the one in use
    void Remove(const QString &id);
    // Minutes without questions before the engine gives its memory back (0: never)
    void SetIdle(int minutes);
    // How much memory the AI may use, in GB (0.9.11, memshare.h): 0 is
    // Automatic (half the memory and 1 GB); 1 GB up to all but 2.5 GB, in
    // 0.5 GB steps. Past ¾ an administrator's password is asked
    // (org.zirah.ai.memory). It applies at once: the engine's ceiling moves
    // while it runs, or the engine starts afresh once it has answered.
    void SetMemory(double gb);
    // What people may hand it: selection, files, explain, office (Zirah AI in
    // Zirah Office; at Strict turning it on asks an administrator)
    void SetSee(const QString &key, bool on);
    // Zirah AI in Zirah Office: draftFirst (a draft in the panel before
    // anything goes into the document), calc (formulas), impress (slides)
    void SetOffice(const QString &key, bool on);
    // Use the graphics chip when there is a real one: auto | off
    void SetGpu(const QString &mode);
    // Pause for some minutes (0: until resumed); Resume; Sleep frees the memory now
    void Pause(int minutes);
    void Resume();
    void Sleep();

    // A question (JSON: source, kind, handed[], messages[], purpose, suggest{});
    // returns its id. The answer streams back to the caller only.
    QString Ask(const QString &request);
    void Stop(const QString &id);
    // Which suggestion of an answer was used (for the log)
    void Used(const QString &id, const QString &what);
    // The log of the last 30 days: the caller's own entries and the
    // computer's events; everyone's with an administrator's password
    QString Log(bool everyone);

    // The professor's pictures (docs/design.md, "The professor's pictures";
    // the user's "Build it", 17 Dec 2026). Their files come like models, one
    // after another (the picture model, its image decoder, and Qwen3 4B when
    // it isn't here: it reads the words); removing them asks an administrator.
    void GetPictures();
    void RemovePictures();
    // A picture (JSON: source, subject (what the person asked), answer (the
    // professor's words about it), language); returns its id. The professor's
    // AI writes it up as an English description first; then the painter
    // (stable-diffusion.cpp from the "ai-pictures" add-on, walled off like the
    // engine) paints it. Only the caller hears: PaintProgress(id, stage, done,
    // total) with stage words|waiting|painting|finishing, then Painted(id,
    // png, info) or PaintFailed(id, why; "" when stopped).
    QString Paint(const QString &request);
    void StopPaint(const QString &id);

    // The person's own models (0.9.6; the user, 21 Dec 2026: "i should be able
    // to include any model my choice, not just limited list"): any chat model
    // in a .gguf file, from this computer or from Hugging Face. Zirah hasn't
    // checked them, so adding one asks an administrator; they run walled off
    // like the listed ones. Removing one is Remove.
    // LookUp: a Hugging Face link or "owner/name"; returns a token, and only
    // the caller hears LookedUp(token, json {ok, why, repo, revision, page,
    // pick, files: [{path, bytes, needGB, memText, fits, parts}], and
    // tooBig: {least, most, can} when none of the model's own files fits:
    // the GB they need and the GB this computer gives a model).
    QString LookUp(const QString &link);
    // One of the files LookUp found: downloaded like a listed model, checked
    // against the fingerprint Hugging Face gives, then against its header
    void AddLink(const QString &repo, const QString &revision, const QString &path);
    // A .gguf file the person hands over open (so the service reads only what
    // they may read), copied in; name is what it's called on their computer
    void AddFile(const QDBusUnixFileDescriptor &file, const QString &name);

signals:
    void Changed();

private:
    struct Request {
        QString id;
        QString caller;     // unique bus name
        uint uid = 0;
        QJsonObject req;
        QElapsedTimer clock;
        QString text;       // answer so far
        bool stopped = false;
        qint64 logAt = 0;
        // The professor (16 Dec 2026): what Zirah does for the person before
        // the answer, chosen from the asker's list, and the buttons it offers
        bool chose = false;
        QJsonArray did;     // [{do, …}] the asker carries out at once (signal Chose)
        QJsonArray buttons; // [{do, …}] offered under the answer
        // Never a dead end (17 Dec 2026): an answer the engine couldn't put in
        // its chat format, or an engine that went away partway, goes again
        // once by itself (before any word was shown)
        int tries = 0;
        int thought = 0;    // pieces of a reasoning model's thinking so far
        bool choosing = false;
        // Zirah's own question: the words for a picture (the paint id); its
        // answer goes to the painting, never to anyone on the bus
        QString paintFor;
        // Sums (0.9.8): the model called its "calculate" tool; the Calculator's
        // answers go back to it (the extra turns) and to the asker's chip
        QJsonArray turns;   // assistant tool calls and tool answers, after the conversation
        QJsonArray sums;    // [{sum, answer}] or [{sum, error}], all rounds
        int rounds = 0;     // answers that called it so far
        qsizetype roundFrom = 0;   // where this round's words start in text
        // Slow here (0.9.12, pace.h): the minutes last told the asker (signal Slow)
        int slowSaid = 0;
        // About how many pieces its answer writes (pace.h; less for a short one: a title)
        double toWrite = aipace::kAnswerPieces;
    };
    struct PaintJob {
        QString id;
        QString caller;
        uint uid = 0;
        QJsonObject req;
        QString words;      // the English description the painter gets
        QString job;        // the painter's job id
        QString stage;      // words, waiting, painting, finishing
        int done = 0, total = 0;
        QElapsedTimer clock;
        bool onGpu = false;
        int tries = 0;
        qint64 movedAt = 0; // when it last got further (ms since the epoch): a stuck painter is stopped
    };

    // ---- the list, the files and the state
    QJsonArray catalog() const;
    QJsonObject model(const QString &id) const;
    bool installed(const QString &id) const;
    // The picture files (models.json "pictures"), and either kind by id
    QJsonObject pictureList() const;
    QJsonObject pictureFile(const QString &id) const;
    QJsonObject anyFile(const QString &id) const;
    // The person's own models (own.json)
    void loadOwn();
    bool saveOwn();
    bool isOwn(const QString &id) const;
    void dropOwn(const QString &id);
    // An own model that didn't come and is gone from the list (refused by its
    // header after its download, or its copy failed): why, kept in state.json
    // ("notAdded") and shown with the failed download till the next one or OK
    // (CancelDownload); deleted: the downloaded file was deleted
    void keepNotAdded(const QString &id, const QString &why, bool deleted);
    void copiesOf(const QString &repo, const std::function<void(const QJsonArray &)> &then);   // a model's .gguf copies on Hugging Face
    void onWithAdded(const QString &id);                         // added while off: on, and in use once it's in
    void usedOnceIn(const QString &id);
    QString ownChecked(const QString &id, const QString &path);   // "" when the file can hold a conversation
    void lookUp(const QString &caller, const QString &token, const QString &link);
    void copySome();
    void copyFailed(const QString &why);
    bool have(const QString &id) const;
    QJsonObject hardware() const;
    bool fits(const QJsonObject &m, const QJsonObject &hw) const;
    double canGive(const QJsonObject &hw) const;                  // the most memory fits() lets a model have, GB
    // The memory the AI may use (memshare.h): what the person chose (0: Automatic), and the GB it comes to
    double chosenGB() const;
    double shareGB(const QJsonObject &hw) const;
    QJsonObject memoryStatus(const QJsonObject &hw) const;
    void applyShare();
    QString outOfMemoryWhy() const;
    QString recommended(const QJsonObject &hw) const;
    QString level() const;
    bool metered() const;
    void load();
    void save();
    void scanInstalled();

    // ---- downloads
    void startDownload(const QString &id);
    void readDownload();
    void finishDownload();
    void failDownload(const QString &why);
    void checkMetered();

    // ---- the engine
    void ensureEngine(const std::function<void(bool, QString)> &then);
    void startEngine();
    void pollStart();
    void startEnded(bool ok, const QString &why);
    void stopEngine();
    void engineIdle();
    void unbreak();
    void runNext();
    void choose(Request &r);
    void answer(Request &r);
    void afterAnswer(Request &r);
    // The model called its tools: the sums worked out, then it answers again
    void calculateFor(Request &r, const QJsonArray &calls);
    void calcStep(const QString &rid, const QJsonArray &calls, int i);
    bool offersCalculator(const Request &r) const;
    QString known(const Request &r) const;
    QJsonArray buildMessages(const QJsonObject &req, const QString &purpose) const;
    int roomFor(const QJsonObject &req) const;
    static QString officePrompt(const QString &purpose);
    static QString workflowsPrompt(const QString &purpose);
    static QString dictationPrompt(const QString &purpose);
    QJsonObject officeStatus() const;
    void finish(const QString &id, const QJsonObject &result);
    void fail(const QString &id, const QString &why);
    void failAll(const QString &why);
    void engineFailed(const QString &id, const QString &why);
    // How fast the model in use is here (pace.h): as measured on this unit
    aipace::Speed paceHere() const;
    // The engine's reading report: the pace kept, and the asker told when it's slow
    void readingNow(const QString &rid, int processed, int total, int cache, qint64 ms);
    // The last chunk's timings: the pace of reading and writing kept
    void notePace(const QJsonObject &last);
    // About this many seconds still to come: the asker told when it's slow (signal Slow)
    void tellPace(Request &r, double toComeSecs);
    // The graphics chip couldn't run the model: the processor from now on,
    // until the person turns "Use the graphics chip" on again (kept in state.json)
    void gpuFailedNow(const QString &why);
    void callerGone(const QString &caller);
    void signalTo(const QString &caller, const QString &name, const QVariantList &args);

    // ---- pictures
    bool painterHere() const;
    QString picturesCantWhy() const;   // "" when this computer can paint
    bool picturesReady() const;
    QJsonObject picturesStatus() const;
    bool paintOnGpu() const;
    int paintEstimate(bool gpu) const;
    bool bothFit() const;
    bool asksForPicture(const QJsonObject &req) const;
    void nextPictureFile();
    void runPaint();
    void paintWords(const QString &paintId, const QString &words);
    void ensurePainter(const std::function<void(bool, QString)> &then);
    void startPainter();
    void pollPainterStart();
    void painterStarted(bool ok, const QString &why);
    void submitPaint();
    void pollPaint();
    void paintEnded(const QString &id, const QString &why, const QByteArray &png = {}, const QJsonObject &info = {});
    void stopPainter();
    void paintProgress(PaintJob &p, const QString &stage, int done, int total);
    // polkit's org.zirah.ai.use for a caller, without asking (the person at the computer has it)
    void allowedToUse(const QDBusMessage &msg, uint uid, const std::function<void(bool)> &then);

    // ---- the log
    void logEntry(QJsonObject e);
    void prune();

    // ---- polkit
    // The caller's uid, or kNoCaller when the bus can't say (never 0 then)
    static constexpr uint kNoCaller = uint(-1);
    uint callerUid() const;
    void authorize(const QString &action, const std::function<QString()> &then);
    void authorizeValue(const QString &action, const std::function<QString()> &value);

    QJsonObject m_state;           // /var/lib/zirah-ai/state.json
    QJsonObject m_today;           // today's counts
    QString m_phase = QStringLiteral("asleep");   // asleep, starting, ready, working, broken
    QString m_brokenWhy;
    qint64 m_wallsChecked = 0;     // when the engine last started (its wall check passed)
    QString m_engineUnit;
    bool m_checking = false;       // an answer failed: looking whether the engine is gone
    bool m_answering = false;      // a question is with the engine (not a start-up health check)
    bool m_gpuFailed = false;      // the graphics chip failed the engine: the processor only, until SetGpu (state.json "gpuFailed")
    aitrouble::FailRun m_failRun;  // the model in use failing question after question (trouble.h)
    // What the engine started with (0.9.11): its model, ceiling and context,
    // and whether a new amount of memory waits for it to start afresh
    QString m_engineModel;
    qint64 m_engineCeiling = 0;    // bytes
    int m_engineCtx = 0;
    bool m_restartWhenIdle = false;
    Engine *m_engine = nullptr;
    // Ask Professor's Calculator (0.9.8): whether the loaded model's chat format can call tools
    bool m_canCalc = false;
    aicalc::Client *m_calc = nullptr;
    QTimer m_idle;
    QTimer m_startPoll;            // while the engine starts: loaded yet, or failed?
    QElapsedTimer m_startClock;
    quint64 m_startGen = 0;        // which start a health answer belongs to
    quint64 m_chooseGen = 0;       // which choice a patience timer belongs to
    class QDBusServiceWatcher *m_callers = nullptr;   // the askers' bus names: one that goes, its questions go
    QTimer m_meteredTimer;
    QTimer m_pauseTimer;
    QList<std::function<void(bool, QString)>> m_waiting;   // for the engine to be ready

    QList<Request> m_queue;        // the first one is running
    QHash<QString, QString> m_usedBy;   // request id → caller (for Used)

    // the download in progress
    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QString m_dlId;
    QFile m_dlFile;
    QCryptographicHash *m_dlHash = nullptr;
    qint64 m_dlDone = 0, m_dlTotal = 0, m_dlRate = 0, m_dlLastBytes = 0;
    qint64 m_dlLookAt = 0;      // an own model's header is looked at when this much is here (0: not again)
    QElapsedTimer m_dlClock;
    QString m_dlState;             // "", downloading, waiting (metered), checking, failed
    QString m_dlError;
    QString m_dlName;              // for the words, once a failed own model's entry is gone
    QTimer m_changedSoon;
    // a handed .gguf file being copied in (the download's fields say how far)
    QFile m_copyFrom;
    QTimer m_copyTimer;
    // the person's own models, and what Hugging Face said each page has
    QJsonArray m_own;
    QHash<QString, QJsonObject> m_looked;   // "repo@revision" → {files: [{path, bytes, sha256}]}

    // pictures
    QStringList m_pictureQueue;    // picture files still to download, after the one downloading
    QList<PaintJob> m_paints;      // the first one is being painted
    QString m_paintPhase;          // "", words, starting, painting
    QString m_paintUnit;           // zirah-ai-paint(-gpu).service, while it runs
    bool m_painterUp = false;      // listening, its model configured
    bool m_painterProbe = false;   // a readiness check is out
    bool m_paintPolling = false;   // a progress check is out
    bool m_paintGpuFailed = false; // the graphics chip failed the painter: the processor from now on
    bool m_chatResting = false;    // the chat engine was stopped to make room: questions wait for the picture
    Painter *m_painter = nullptr;
    QTimer m_paintPoll;            // while painting: how far along?
    QTimer m_painterStartPoll;
    QTimer m_paintIdle;            // the painter goes after a few idle minutes
    QElapsedTimer m_painterStartClock;
    quint64 m_paintGen = 0;
    QList<std::function<void(bool, QString)>> m_painterWaiting;
};
