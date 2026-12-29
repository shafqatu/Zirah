#pragma once
// Zirah's AI service (org.zirah.AI on the system bus, src/ai/aid) for QML,
// as the singleton Ai: Control Panel › AI Assistant, Security Center, Welcome,
// the shell's AI light, panel and Explain this request, and Ask Professor.
//
//   status (the service's Status(), see docs/design.md "Built-in AI"):
//     {present, on, level: standard|strict, model (id in use), recommended,
//      state: off|nomodel|asleep|starting|ready|working|paused|broken, brokenWhy,
//      pausedUntil (epoch s, -1 until resumed), working: {source, kind, purpose, ms, handed[]},
//      wallsChecked (epoch s), idleMinutes, sees: {selection, files, explain}, gpu: auto|off,
//      engine: {unit, usesGpu, memMB}, hardware: {memGB, cores, gpu: {name, driver, usable, vramGB, vulkan}},
//      models: [{id, name, by, tier, license, what, repo, revision, file, bytes, sha256, needGB, memText,
//                speed, smart, installed, inUse, since, fits, recommended}],
//      download: {id, state: downloading|waiting|checking|copying|failed, done, total, rate, error,
//                 name, own; for an own model that didn't come and is gone from the list
//                 (0.9.9): dropped, deleted (the downloaded file was), whyKey ("helper" or "");
//                 kept till cancelDownload() or the next download, the service's restarts too},
//      metered, disk: {modelsBytes, freeBytes, totalBytes}, today: {date, answers, ms, hours[24]}, queue,
//      memory (0.9.11, src/ai/aid/memshare.h): {chosenGB (0: Automatic), shareGB (what the AI may use),
//              autoGB, leastGB, mostGB, warnGB (past it: amber and an administrator), stepGB, keepGB;
//              while the engine runs: ceilingGB, ctx; waiting: a new amount waits for its answer},
//      pictures: {addon, painter (the add-on is here), cant ("" or why this computer can't paint),
//                 files: [{id, name, by, license, bytes, installed}], text, textName, textInstalled, textBytes,
//                 ready, needBytes, allBytes, coming[] (files still to download), gpu, estimateSecs, measured,
//                 size, steps, painting: {stage, done, total, ms}, queue, chatResting, unit}}
//
// Asking: ask({source, kind: typed|text|file|security, purpose: chat|explain,
//              handed: [{kind, label, size}], messages: [{role, content}],
//              suggest: suggestCatalog()}) returns an id at once; the answer
// streams back through token(id, text), then done(id, {text, ms, model,
// modelName, suggestions: [{do: page|app|copy|set, id, key, value}], stopped})
// or failed(id, why). Only this program hears its answers.
//
// The chat window (0.9.6) adds its wishes to a request (src/ai/aid/wishes.h):
// style (plain|short|teacher|formal|own), ownStyle, about, project {name,
// instructions}, think, creativity (steady|balanced|inventive) and answerIn (a
// language code); with think, thinking(id, text) streams the model's thinking
// before the answer's tokens. purpose "title" answers with a conversation's
// name (done's text: one short line). slow(id, minutes): the model is slow on
// this computer, about that many minutes still to come (0.9.12; 0: not slow).
//
// Painting (the professor's pictures): paint({source, subject, answer})
// returns an id at once; paintProgress(id, stage: words|waiting|painting|
// finishing, done, total) as it goes, then painted(id, url, {ms, width,
// height, gpu, words}) with the PNG kept in the person's runtime folder
// (gone at log-out; Save keeps it), or paintFailed(id, why; "" if stopped).
//
// ZIRAH_AI_SAMPLE=file.json (ai-sample.json) shows that status instead of
// asking the service, and answers with a made-up reply, for pictures.
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QQmlEngine;

class AiClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Ai)
    QML_SINGLETON
    Q_PROPERTY(bool present READ present NOTIFY changed)
    // The service has answered (or failed to) at least once: until then
    // present is false only because nothing is known yet
    Q_PROPERTY(bool checked READ checked NOTIFY changed)
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)        // what is being done now, "" if nothing
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)     // the last refusal or failure, plain words
    Q_PROPERTY(bool sample READ sample CONSTANT)
    // The pictures add-on ("ai-pictures") as Zirah's updates see it:
    // {system (this Zirah takes add-ons), available (offered for this
    // version, or here), state, progress, size, error}; read by
    // refreshPicturesAddon(), and every few seconds while it comes
    Q_PROPERTY(QVariantMap picturesAddon READ picturesAddon NOTIFY picturesAddonChanged)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit AiClient(QObject *parent);
    // One for the whole program: QML's Ai is the one C++ gets from instance()
    static AiClient *create(QQmlEngine *, QJSEngine *);
    static AiClient *instance();

    bool present() const { return m_status.value(QStringLiteral("present")).toBool(); }
    bool checked() const { return m_checked; }
    QVariantMap status() const { return m_status; }
    bool on() const { return m_status.value(QStringLiteral("on")).toBool(); }
    QString state() const { return m_status.value(QStringLiteral("state")).toString(); }
    QString busy() const { return m_busy; }
    QString error() const { return m_error; }
    bool sample() const { return !m_sample.isEmpty(); }
    QVariantMap picturesAddon() const { return m_picturesAddon; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setOn(bool on);
    Q_INVOKABLE void download(const QString &id);
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void use(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void setIdle(int minutes);
    // How much memory the AI may use, GB (0: Automatic); past status.memory.warnGB
    // it asks for an administrator's password (0.9.11)
    Q_INVOKABLE void setMemory(double gb);
    Q_INVOKABLE void setSee(const QString &key, bool on);
    // Zirah AI in Zirah Office: draftFirst, calc, impress (its on switch is setSee("office", on))
    Q_INVOKABLE void setOffice(const QString &key, bool on);
    Q_INVOKABLE void setGpu(const QString &mode);
    Q_INVOKABLE void pause(int minutes);
    Q_INVOKABLE void resume();
    Q_INVOKABLE void sleep();
    Q_INVOKABLE void clearError();

    Q_INVOKABLE QString ask(const QVariantMap &request);
    Q_INVOKABLE void stop(const QString &id);
    Q_INVOKABLE void used(const QString &id, const QString &what);
    // The log: the caller's own entries and the computer's events (everyone's
    // asks for an administrator's password); arrives through logLoaded
    Q_INVOKABLE void loadLog(bool everyone);

    // The professor's pictures: fetch their files (the add-on itself comes
    // through Zirah's updates, Addons.install), remove them, paint, stop
    Q_INVOKABLE void getPictures();
    // The add-on itself (an administrator's password, as for every add-on)
    Q_INVOKABLE void installPicturesAddon();
    Q_INVOKABLE void refreshPicturesAddon();
    Q_INVOKABLE void removePictures();
    Q_INVOKABLE QString paint(const QVariantMap &request);
    Q_INVOKABLE void stopPaint(const QString &id);
    // "about a minute", "about 6 minutes"
    Q_INVOKABLE QString aboutTime(int seconds) const;

    // What a suggestion may be: Control Panel pages, installed apps, and the
    // few settings the assistant may offer to change (each after a confirm box)
    Q_INVOKABLE QVariantMap suggestCatalog() const;
    // Words for a suggestion ({do, id, key, value}) as a button says them:
    // {label, does, icon (FxIcon id or ""), confirm (for settings: what changes)}
    Q_INVOKABLE QVariantMap describe(const QVariantMap &suggestion) const;

    // Sizes and times in words
    Q_INVOKABLE QString bytes(double n) const;

    // The person's own models (0.9.6): a Hugging Face page's .gguf files
    // (lookedUp brings them: {ok, why, repo, revision, page, pick, files,
    // tooBig: {least, most, can} when none of the model's own files fits}),
    // one of them added and downloaded, or a .gguf file on this computer
    // handed to the service open (it reads only what the person may read).
    // Adding asks an administrator's password.
    Q_INVOKABLE void lookUp(const QString &link);
    Q_INVOKABLE void addLink(const QString &repo, const QString &revision, const QString &path);
    Q_INVOKABLE void addFile(const QString &pathOrUrl);

signals:
    void changed();
    void busyChanged();
    void errorChanged();
    void picturesAddonChanged();
    void token(const QString &id, const QString &text);
    void thinking(const QString &id, const QString &text);
    void done(const QString &id, const QVariantMap &result);
    void failed(const QString &id, const QString &why);
    // Before the answer: what the person asked to have done ({do: [actions]}),
    // for the professor to carry out at once (src/shell/professoracts.h)
    void chose(const QString &id, const QVariantMap &picks);
    void slow(const QString &id, int minutes);
    void logLoaded(const QVariantList &entries, bool everyone);
    void paintProgress(const QString &id, const QString &stage, int done, int total);
    void painted(const QString &id, const QString &url, const QVariantMap &info);
    void paintFailed(const QString &id, const QString &why);
    void lookedUp(const QVariantMap &result);

private slots:
    void onToken(const QString &id, const QString &text);
    void onThinking(const QString &id, const QString &text);
    void onDone(const QString &id, const QString &result);
    void onFailed(const QString &id, const QString &why);
    void onChose(const QString &id, const QString &json);
    void onSlow(const QString &id, int minutes);
    void onPaintProgress(const QString &id, const QString &stage, int done, int total);
    void onPainted(const QString &id, const QByteArray &png, const QString &info);
    void onPaintFailed(const QString &id, const QString &why);
    void onLookedUp(const QString &token, const QString &json);
    void serviceRestarted();

private:
    void call(const QString &method, const QVariantList &args, const QString &doing);
    void setStatus(const QVariantMap &s);
    void setError(const QString &e);
    void sampleAnswer(const QString &id, const QVariantMap &request);

    QVariantMap m_status;
    bool m_checked = false;
    QString m_busy, m_error;
    QString m_sample;
    QTimer m_refreshSoon;
    QString m_lookToken;                  // the latest LookUp's: an older one's answer is dropped
    QHash<QString, QString> m_ids;        // service id → local id
    QHash<QString, QStringList> m_early;  // signals for ids not yet mapped
    QSet<QString> m_asking;               // local ids asked, the service's id not back yet
    QSet<QString> m_stopEarly;            // local ids stopped before the service's id came back
    // the same for pictures
    QHash<QString, QString> m_paintIds;
    QHash<QString, QList<std::function<void()>>> m_paintEarly;
    QSet<QString> m_paintAsking, m_paintStopEarly;
    QVariantMap m_picturesAddon;
    QTimer m_addonPoll;
    int m_next = 1;
};
