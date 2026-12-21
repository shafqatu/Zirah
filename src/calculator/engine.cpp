// libqalculate first: Qt's signals/slots/emit macros must not reach its headers.
#include <libqalculate/qalculate.h>

#include "engine.h"
#include "worker.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>

namespace
{
CalcEngine *s_instance = nullptr;
QString s_startMode, s_startTab;
bool s_demo = false;
constexpr int HistoryLimit = 200;

QString stateDir()
{
    QString base = qEnvironmentVariable("XDG_STATE_HOME");
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.local/state");
    return base + QStringLiteral("/zirah");
}
QString historyFile() { return stateDir() + QStringLiteral("/calculator-history.json"); }
QString sheetFile() { return stateDir() + QStringLiteral("/calculator-worksheet.json"); }
QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/calculator.conf");
}

// The design's examples, for --demo (screenshots and trying things out)
const QStringList demoSheet = {
    QStringLiteral("240 + 15%"),
    QStringLiteral("2 m + 30 cm"),
    QStringLiteral("(3 + 4i) × (1 − 2i)"),
    QStringLiteral("sqrt(-4)"),
    QStringLiteral("d/dx x^3 · sin(x)"),
    QStringLiteral("integrate(x^2, 0, 3)"),
    QStringLiteral("f(x) = sin(x) · e^(−x/5)"),
    QStringLiteral("g(x) = 0.05x"),
    QStringLiteral("6.022e23 × 2 mol"),
};
} // namespace

CalcEngine::CalcEngine(QObject *parent) : QObject(parent)
{
    s_instance = this;
    qRegisterMetaType<ProgramMap>("ProgramMap");
    if (!s_demo) m_settings = new QSettings(settingsFile(), QSettings::IniFormat, this);
    m_degrees = setting(QStringLiteral("degrees"), false).toBool();
    loadHistory();

    m_busyTimer.setSingleShot(true);
    m_busyTimer.setInterval(450);
    connect(&m_busyTimer, &QTimer::timeout, this, &CalcEngine::updateBusy);

    m_worker = new CalcWorker;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &CalcWorker::started, this, [this](bool ok, const QVariantList &examples, const QVariantList &constants, const QVariantMap &rates) {
        m_ready = ok;
        m_failed = !ok;
        m_examples = examples;
        m_constants = constants;
        m_rates = rates;
        emit readyChanged();
        emit unitsChanged();
        // What was asked before the definitions had loaded
        for (Channel *ch : {&m_simpleCh, &m_sheetCh, &m_solveCh, &m_convertCh}) {
            if (ch->waiting && !ch->inFlight) {
                ch->waiting = false;
                request(*ch, ch->send);
            }
        }
    });
    connect(m_worker, &CalcWorker::simpleDone, this, [this](int, const QVariantMap &r) {
        m_simple = r;
        finished(m_simpleCh);
        emit simpleChanged();
    });
    connect(m_worker, &CalcWorker::sheetDone, this, [this](int, const QVariantList &lines, const QVariantList &functions, const ProgramMap &programs) {
        m_sheet = lines;
        m_functions = functions;
        m_programs = programs;
        ++m_sheetRevision;
        finished(m_sheetCh);
        emit sheetChanged();
    });
    connect(m_worker, &CalcWorker::solveDone, this, [this](int, const QVariantMap &r) {
        m_solution = r;
        finished(m_solveCh);
        emit solutionChanged();
    });
    connect(m_worker, &CalcWorker::convertDone, this, [this](int, const QVariantMap &r) {
        m_conversion = r;
        finished(m_convertCh);
        emit conversionChanged();
    });
    connect(m_worker, &CalcWorker::ratesDone, this, [this](bool ok, const QString &message, const QVariantList &examples, const QVariantMap &rates) {
        m_updatingRates = false;
        m_examples = examples;
        m_rates = rates;
        emit updatingRatesChanged();
        emit unitsChanged();
        emit ratesUpdated(ok, message);
        // Answers that used the old rates
        if (!m_lastLines.isEmpty()) setSheet(m_lastLines);
        if (!m_lastConversion.isEmpty()) convert(m_lastConversion);
    });

    m_thread.setObjectName(QStringLiteral("libqalculate"));
    m_thread.start();
    QMetaObject::invokeMethod(m_worker, &CalcWorker::start, Qt::QueuedConnection);
}

CalcEngine::~CalcEngine()
{
    // A stop() still on its way must not outlive the Calculator; then cut a long sum short.
    QThreadPool::globalInstance()->waitForDone();
    if (m_ready && CALCULATOR) CALCULATOR->abort();
    m_thread.quit();
    m_thread.wait();
    if (s_instance == this) s_instance = nullptr;
}

CalcEngine *CalcEngine::instance() { return s_instance; }

void CalcEngine::setStart(const QString &mode, const QString &tab, bool demo)
{
    s_startMode = mode;
    s_startTab = tab;
    s_demo = demo;
}

QString CalcEngine::startMode() const { return s_startMode; }
QString CalcEngine::startTab() const { return s_startTab; }
bool CalcEngine::demo() const { return s_demo; }

// ---- requests ------------------------------------------------------------------

void CalcEngine::request(Channel &ch, std::function<void(int)> send)
{
    ch.send = std::move(send);
    if (!m_ready || ch.inFlight) {
        ch.waiting = true;
        // The one running is out of date: if it has taken a while, stop it
        if (ch.inFlight && ch.since.elapsed() > 400) stop();
        return;
    }
    ch.waiting = false;
    ch.inFlight = true;
    ch.since.start();
    ch.send(++ch.sent);
    if (!m_busyTimer.isActive()) m_busyTimer.start();
}

void CalcEngine::finished(Channel &ch)
{
    ch.inFlight = false;
    if (ch.waiting) {
        ch.waiting = false;
        request(ch, ch.send);
    }
    updateBusy();
}

void CalcEngine::updateBusy()
{
    bool busy = false, running = false;
    for (const Channel *ch : {&m_simpleCh, &m_sheetCh, &m_solveCh, &m_convertCh}) {
        running = running || ch->inFlight;
        if (ch->inFlight && ch->since.elapsed() > 350) busy = true;
    }
    if (busy != m_busy) {
        m_busy = busy;
        emit busyChanged();
    }
    if (running) m_busyTimer.start();
}

void CalcEngine::stop()
{
    if (!m_ready) return;
    // abort() waits for the calculation to wind down; keep that off the window's thread.
    QThreadPool::globalInstance()->start([] {
        if (CALCULATOR) CALCULATOR->abort();
    });
}

void CalcEngine::evaluateSimple(const QString &expression)
{
    request(m_simpleCh, [this, expression](int id) {
        QMetaObject::invokeMethod(m_worker, "runSimple", Qt::QueuedConnection, Q_ARG(int, id), Q_ARG(QString, expression));
    });
}

void CalcEngine::setSheet(const QStringList &lines)
{
    m_lastLines = lines;
    const bool degrees = m_degrees;
    request(m_sheetCh, [this, lines, degrees](int id) {
        QMetaObject::invokeMethod(m_worker, "runSheet", Qt::QueuedConnection, Q_ARG(int, id), Q_ARG(QStringList, lines), Q_ARG(bool, degrees));
    });
}

void CalcEngine::solve(const QString &equation)
{
    m_lastEquation = equation;
    const bool degrees = m_degrees;
    request(m_solveCh, [this, equation, degrees](int id) {
        QMetaObject::invokeMethod(m_worker, "runSolve", Qt::QueuedConnection, Q_ARG(int, id), Q_ARG(QString, equation), Q_ARG(bool, degrees));
    });
}

void CalcEngine::convert(const QString &text)
{
    m_lastConversion = text;
    request(m_convertCh, [this, text](int id) {
        QMetaObject::invokeMethod(m_worker, "runConvert", Qt::QueuedConnection, Q_ARG(int, id), Q_ARG(QString, text));
    });
}

void CalcEngine::setDegrees(bool on)
{
    if (on == m_degrees) return;
    m_degrees = on;
    setSetting(QStringLiteral("degrees"), on);
    emit degreesChanged();
    setSheet(m_lastLines);
    if (!m_lastEquation.isEmpty()) solve(m_lastEquation);
}

void CalcEngine::updateRates()
{
    if (m_updatingRates || !m_ready) return;
    m_updatingRates = true;
    emit updatingRatesChanged();
    QMetaObject::invokeMethod(m_worker, &CalcWorker::runFetchRates, Qt::QueuedConnection);
}

// ---- history, settings and the saved worksheet ---------------------------------------

void CalcEngine::loadHistory()
{
    m_history.clear();
    if (s_demo) {
        m_history << QVariantMap{{QStringLiteral("expr"), QStringLiteral("1,240 × 15%")}, {QStringLiteral("result"), QStringLiteral("186")}};
        return;
    }
    QFile f(historyFile());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonArray list = QJsonDocument::fromJson(f.readAll()).array();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("expr")).toString().isEmpty()) continue;
        m_history << o.toVariantMap();
        if (m_history.size() >= HistoryLimit) break;
    }
}

void CalcEngine::saveHistory() const
{
    if (s_demo) return;
    QDir().mkpath(stateDir());
    QSaveFile f(historyFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonArray::fromVariantList(m_history)).toJson(QJsonDocument::Indented));
    f.commit();
}

void CalcEngine::addHistory(const QString &expression, const QString &result)
{
    if (expression.trimmed().isEmpty() || result.isEmpty()) return;
    if (!m_history.isEmpty()) {
        const QVariantMap last = m_history.first().toMap();
        if (last.value(QStringLiteral("expr")) == expression && last.value(QStringLiteral("result")) == result) return;
    }
    m_history.prepend(QVariantMap{{QStringLiteral("expr"), expression}, {QStringLiteral("result"), result},
                                  {QStringLiteral("time"), QDateTime::currentDateTime().toString(Qt::ISODate)}});
    while (m_history.size() > HistoryLimit) m_history.removeLast();
    saveHistory();
    emit historyChanged();
}

void CalcEngine::clearHistory()
{
    m_history.clear();
    saveHistory();
    emit historyChanged();
}

QVariant CalcEngine::setting(const QString &key, const QVariant &fallback) const
{
    return m_settings ? m_settings->value(key, fallback) : fallback;
}

void CalcEngine::setSetting(const QString &key, const QVariant &value)
{
    if (!m_settings) return;
    QDir().mkpath(QFileInfo(m_settings->fileName()).absolutePath());
    m_settings->setValue(key, value);
}

QStringList CalcEngine::savedSheet() const
{
    if (s_demo) return demoSheet;
    QFile f(sheetFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    QStringList lines;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("lines")).toArray())
        lines << v.toString();
    return lines;
}

void CalcEngine::saveSheet(const QStringList &lines)
{
    if (s_demo) return;
    QDir().mkpath(stateDir());
    QSaveFile f(sheetFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("lines"), QJsonArray::fromStringList(lines)}}).toJson(QJsonDocument::Indented));
    f.commit();
}
