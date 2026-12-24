// libqalculate first: Qt's signals/slots/emit macros must not reach its headers.
#include <libqalculate/qalculate.h>

#include "engine.h"
#include "language.h"
#include "programrun.h"
#include "worker.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <algorithm>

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
QString programFile() { return stateDir() + QStringLiteral("/calculator-program.json"); }
constexpr int OutputLimit = 6000;         // lines kept in the Program tab's output
constexpr qint64 ProgramFileLimit = 1 << 20;
QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/calculator.conf");
}

// The design's examples, for --demo (screenshots and trying things out)
const QStringList demoSheet = {
    QStringLiteral("240 + 15%"),
    QStringLiteral("2 m + 30 cm"),
    QStringLiteral("d/dx x^3 · sin(x)"),
    QStringLiteral("f(x) = sin(x) · e^(−x/5)"),
    QStringLiteral("g(x) = 0.05x"),
    QStringLiteral("6.022e23 × 2 mol"),
};

QVariantList listOf(const QVector<calclang::Variable> &vars)
{
    QVariantList out;
    for (const calclang::Variable &v : vars)
        out << QVariantMap{{QStringLiteral("name"), v.name}, {QStringLiteral("rows"), v.rows}, {QStringLiteral("cols"), v.cols},
                           {QStringLiteral("kind"), v.kind}, {QStringLiteral("preview"), v.preview}};
    return out;
}
} // namespace

CalcEngine::CalcEngine(QObject *parent) : QObject(parent)
{
    s_instance = this;
    qRegisterMetaType<ProgramMap>("ProgramMap");
    if (!s_demo) m_settings = new QSettings(settingsFile(), QSettings::IniFormat, this);
    m_degrees = setting(QStringLiteral("degrees"), false).toBool();
    m_memory = s_demo ? QStringLiteral("42") : setting(QStringLiteral("memory"), QString()).toString();
    loadHistory();
    if (s_demo) {
        m_sheetLines = demoSheet;
        m_sheetColours = {{QStringLiteral("g"), QStringLiteral("red")}};
    } else if (QFile f(sheetFile()); f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        for (const QJsonValue &v : o.value(QStringLiteral("lines")).toArray()) m_sheetLines << v.toString();
        m_sheetColours = o.value(QStringLiteral("colours")).toObject().toVariantMap();
    }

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
        nextMemoryOp();
    });
    connect(m_worker, &CalcWorker::memoryDone, this, [this](int gen, const QVariantMap &r) {
        m_memoryInFlight = false;
        if (gen == m_memoryGen && r.value(QStringLiteral("error")).toString().isEmpty()) {
            QString plain = r.value(QStringLiteral("plain")).toString();
            if (plain == QLatin1String("0")) plain.clear();
            if (plain != m_memory) {
                m_memory = plain;
                setSetting(QStringLiteral("memory"), m_memory);
                emit memoryChanged();
            }
        }
        nextMemoryOp();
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

    // Programs: their own thread, so a long one never holds up a sum
    qRegisterMetaType<calclang::Result>("calclang::Result");
    m_runner = new ProgramRunner(&m_programStop);
    m_runner->moveToThread(&m_programThread);
    connect(&m_programThread, &QThread::finished, m_runner, &QObject::deleteLater);
    connect(m_runner, &ProgramRunner::done, this, &CalcEngine::programDone);
    m_programTimer.setSingleShot(true);
    m_programTimer.setInterval(300);
    connect(&m_programTimer, &QTimer::timeout, this, [this] {
        if (m_programInFlight && !m_programRunning) {
            m_programRunning = true;
            emit programChanged();
        }
    });
    m_programThread.setObjectName(QStringLiteral("programs"));
    m_programThread.start();
}

CalcEngine::~CalcEngine()
{
    // A stop() still on its way must not outlive the Calculator; then cut a long sum short.
    QThreadPool::globalInstance()->waitForDone();
    if (m_ready && CALCULATOR) CALCULATOR->abort();
    m_thread.quit();
    m_programStop = true;
    m_programThread.quit();
    m_thread.wait();
    m_programThread.wait();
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

QString CalcEngine::caps(const QString &text) const
{
    return QLocale(zirah::language::current()).toUpper(text);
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

QStringList CalcEngine::savedSheet() const { return m_sheetLines; }

void CalcEngine::saveSheet(const QStringList &lines)
{
    m_sheetLines = lines;
    writeSheet();
}

void CalcEngine::writeSheet() const
{
    if (s_demo) return;
    QDir().mkpath(stateDir());
    QSaveFile f(sheetFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    QJsonObject o{{QStringLiteral("lines"), QJsonArray::fromStringList(m_sheetLines)}};
    if (!m_sheetColours.isEmpty()) o.insert(QStringLiteral("colours"), QJsonObject::fromVariantMap(m_sheetColours));
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

void CalcEngine::setLineColour(const QString &name, const QString &colour)
{
    if (name.isEmpty() || m_sheetColours.value(name).toString() == colour) return;
    if (colour.isEmpty()) m_sheetColours.remove(name);
    else m_sheetColours.insert(name, colour);
    writeSheet();
    emit sheetColoursChanged();
}

// ---- the keypad's memory ------------------------------------------------------------

void CalcEngine::memoryAdd(const QString &value, bool subtract)
{
    if (value.trimmed().isEmpty()) return;
    m_memoryOps << qMakePair(value, subtract);
    nextMemoryOp();
}

void CalcEngine::nextMemoryOp()
{
    if (m_memoryInFlight || m_memoryOps.isEmpty() || !m_ready) return;
    const auto op = m_memoryOps.takeFirst();
    const QString sum = QStringLiteral("(%1) %2 (%3)").arg(m_memory.isEmpty() ? QStringLiteral("0") : m_memory,
                                                           op.second ? QStringLiteral("-") : QStringLiteral("+"), op.first);
    m_memoryInFlight = true;
    QMetaObject::invokeMethod(m_worker, "runMemory", Qt::QueuedConnection, Q_ARG(int, m_memoryGen), Q_ARG(QString, sum));
}

void CalcEngine::memoryClear()
{
    m_memoryOps.clear();
    ++m_memoryGen;            // (a sum still at the worker is forgotten)
    if (m_memory.isEmpty()) return;
    m_memory.clear();
    setSetting(QStringLiteral("memory"), m_memory);
    emit memoryChanged();
}

// ---- programs ----------------------------------------------------------------------

QVariantList CalcEngine::programExamples() const
{
    QVariantList out;
    for (const auto &e : calclang::examples())
        out << QVariantMap{{QStringLiteral("title"), e.first}, {QStringLiteral("text"), e.second}};
    return out;
}

QVariantMap CalcEngine::programFigure() const
{
    if (!m_hasFigure) return {};
    QVariantList series;
    for (const calclang::Series &s : m_figure.series)
        series << QVariantMap{{QStringLiteral("label"), s.label}, {QStringLiteral("colour"), s.colour}, {QStringLiteral("dash"), s.dash},
                              {QStringLiteral("marker"), s.marker.isNull() ? QString() : QString(s.marker)},
                              {QStringLiteral("bars"), s.bars}, {QStringLiteral("line"), s.line}};
    return {{QStringLiteral("title"), m_figure.title}, {QStringLiteral("xLabel"), m_figure.xLabel}, {QStringLiteral("yLabel"), m_figure.yLabel},
            {QStringLiteral("legend"), m_figure.legend}, {QStringLiteral("series"), series}};
}

void CalcEngine::runProgram(const QString &text)
{
    // A newer run replaces any still waiting, and the one running gives way
    m_programJobs.erase(std::remove_if(m_programJobs.begin(), m_programJobs.end(), [](const ProgramJob &j) { return j.run; }),
                        m_programJobs.end());
    m_programJobs.prepend(ProgramJob{true, text});
    if (m_programInFlight) m_programStop = true;
    sendProgram();
}

void CalcEngine::runCommand(const QString &line)
{
    const QString cmd = line.trimmed();
    if (cmd.isEmpty()) return;
    if (cmd == QLatin1String("clc")) {     // clears what's shown here
        clearProgramOutput();
        return;
    }
    m_programJobs << ProgramJob{false, cmd};
    sendProgram();
}

void CalcEngine::stopProgram()
{
    m_programJobs.clear();
    if (m_programInFlight) m_programStop = true;
}

void CalcEngine::clearProgramOutput()
{
    m_programOutput.clear();
    emit programOutputChanged();
}

void CalcEngine::appendOutput(const QStringList &lines, const QString &kind)
{
    for (const QString &line : lines) m_programOutput << QVariantMap{{QStringLiteral("text"), line}, {QStringLiteral("kind"), kind}};
    if (m_programOutput.size() > OutputLimit) m_programOutput = m_programOutput.mid(m_programOutput.size() - OutputLimit);
    emit programOutputChanged();
}

void CalcEngine::sendProgram()
{
    if (m_programInFlight || m_programJobs.isEmpty()) return;
    const ProgramJob job = m_programJobs.takeFirst();
    m_programStop = false;
    const int id = ++m_programSent;
    m_programInFlight = id;
    appendOutput({QStringLiteral(">> ") + (job.run ? tr("run", "the >> line: the whole program was run") : job.text)}, QStringLiteral("in"));
    m_programTimer.start();
    ProgramRunner *runner = m_runner;
    const QString text = job.text;
    if (job.run) QMetaObject::invokeMethod(runner, [runner, id, text] { runner->run(id, text); }, Qt::QueuedConnection);
    else QMetaObject::invokeMethod(runner, [runner, id, text] { runner->command(id, text); }, Qt::QueuedConnection);
}

void CalcEngine::programDone(int id, bool run, const calclang::Result &r)
{
    if (id != m_programInFlight) return;
    m_programInFlight = 0;
    appendOutput(r.output, QStringLiteral("out"));
    if (!r.ok) {
        if (run && !r.stopped && r.errorLine > 0) appendOutput({tr("Line %1: %2").arg(r.errorLine).arg(r.error)}, QStringLiteral("error"));
        else appendOutput({r.error}, QStringLiteral("error"));
    }
    m_programVariables = listOf(r.variables);
    if (run) {
        m_programErrorLine = r.ok || r.stopped ? 0 : r.errorLine;
        m_programError = r.ok ? QString() : r.error;
    }
    if (run || !r.figures.isEmpty()) {
        m_hasFigure = !r.figures.isEmpty();
        if (m_hasFigure) m_figure = r.figures.last();
        emit figureChanged();
    }
    m_programStop = false;
    sendProgram();
    if (!m_programInFlight) {
        m_programTimer.stop();
        m_programRunning = false;
    }
    emit programChanged();
}

QVariantMap CalcEngine::savedProgram() const
{
    if (s_demo) {
        const auto list = calclang::examples();
        return {{QStringLiteral("text"), list.isEmpty() ? QString() : list.first().second}, {QStringLiteral("path"), QStringLiteral("squares.calc")}};
    }
    QFile f(programFile());
    if (!f.open(QIODevice::ReadOnly)) return {{QStringLiteral("text"), QString()}, {QStringLiteral("path"), QString()}};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    return {{QStringLiteral("text"), o.value(QStringLiteral("text")).toString()}, {QStringLiteral("path"), o.value(QStringLiteral("path")).toString()}};
}

void CalcEngine::saveProgram(const QString &text, const QString &path)
{
    if (s_demo) return;
    QDir().mkpath(stateDir());
    QSaveFile f(programFile());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("text"), text}, {QStringLiteral("path"), path}}).toJson(QJsonDocument::Indented));
    f.commit();
}

void CalcEngine::chooseProgramFile(bool save, const QString &name)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const QString token = QStringLiteral("zirahcalculator%1").arg(QRandomGenerator::global()->bounded(1000000));
    const QString sender = bus.baseService().mid(1).replace(u'.', u'_');
    const QString path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), path, QStringLiteral("org.freedesktop.portal.Request"),
                QStringLiteral("Response"), this, SLOT(onPortalResponse(uint, QVariantMap)));
    m_choosing = token;
    m_choosingSave = save;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"),
                                                    save ? QStringLiteral("SaveFile") : QStringLiteral("OpenFile"));
    QVariantMap options{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    if (save) options.insert(QStringLiteral("current_name"), name.isEmpty() ? QStringLiteral("program.calc") : name);
    m << QString() << (save ? tr("Save the program") : tr("Open a program")) << options;
    bus.asyncCall(m);
}

void CalcEngine::onPortalResponse(uint response, const QVariantMap &results)
{
    if (m_choosing.isEmpty()) return;
    m_choosing.clear();
    if (response != 0) return;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (!uris.isEmpty()) emit programFileChosen(m_choosingSave, QUrl(uris.first()).toLocalFile());
}

QVariantMap CalcEngine::readProgramFile(const QString &path) const
{
    const QString name = QFileInfo(path).fileName();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Couldn't open %1").arg(name)}};
    if (f.size() > ProgramFileLimit)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("%1 is too big to be a program").arg(name)}};
    return {{QStringLiteral("ok"), true}, {QStringLiteral("text"), QString::fromUtf8(f.readAll())}};
}

QVariantMap CalcEngine::writeProgramFile(const QString &path, const QString &text) const
{
    QString to = path;
    if (QFileInfo(to).suffix().isEmpty()) to += QStringLiteral(".calc");
    QSaveFile f(to);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0 || !f.commit())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Couldn't save %1").arg(QFileInfo(to).fileName())}};
    return {{QStringLiteral("ok"), true}, {QStringLiteral("path"), to}};
}
