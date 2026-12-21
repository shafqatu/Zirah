#pragma once
// The calculator for QML (singleton Calc). Sums, the worksheet, Solve and
// Units go to the libqalculate thread (worker.h); the newest answers come
// back as properties. Typing faster than answers arrive only sends the latest
// text once the current one is done, and a stale long calculation is stopped.
// Also keeps the history (~/.local/state/zirah/calculator-history.json) and
// the settings (~/.config/zirah/calculator.conf).
#include "program.h"

#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QVariantMap>
#include <functional>

class CalcWorker;

class CalcEngine : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Calc)
    QML_SINGLETON
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY readyChanged)
    Q_PROPERTY(bool degrees READ degrees WRITE setDegrees NOTIFY degreesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)                     // something has taken a while
    Q_PROPERTY(QVariantMap simple READ simple NOTIFY simpleChanged)       // { expr, display, plain, error }
    Q_PROPERTY(QVariantList sheet READ sheet NOTIFY sheetChanged)         // one answer per worksheet line
    Q_PROPERTY(QVariantList functions READ functions NOTIFY sheetChanged) // [{ name, param, colour, drawable }]
    Q_PROPERTY(int sheetRevision READ sheetRevision NOTIFY sheetChanged)
    Q_PROPERTY(QVariantMap solution READ solution NOTIFY solutionChanged)
    Q_PROPERTY(QVariantMap conversion READ conversion NOTIFY conversionChanged)
    Q_PROPERTY(QVariantList unitExamples READ unitExamples NOTIFY unitsChanged)
    Q_PROPERTY(QVariantList constants READ constants NOTIFY unitsChanged)
    Q_PROPERTY(QVariantMap rates READ rates NOTIFY unitsChanged)          // { date, days, canFetch }
    Q_PROPERTY(bool updatingRates READ updatingRates NOTIFY updatingRatesChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)   // newest first: [{ expr, result, time }]
    Q_PROPERTY(QString startMode READ startMode CONSTANT)                 // --simple / --advanced, else ""
    Q_PROPERTY(QString startTab READ startTab CONSTANT)                   // --tab
    Q_PROPERTY(bool demo READ demo CONSTANT)                              // --demo: the design's examples, nothing saved

  public:
    explicit CalcEngine(QObject *parent = nullptr);
    ~CalcEngine() override;
    static CalcEngine *instance();
    static void setStart(const QString &mode, const QString &tab, bool demo);

    /** A worksheet function compiled for the graph, or null. */
    ProgramPtr program(const QString &name) const { return m_programs.value(name); }

    bool ready() const { return m_ready; }
    bool failed() const { return m_failed; }
    bool degrees() const { return m_degrees; }
    void setDegrees(bool on);
    bool busy() const { return m_busy; }
    QVariantMap simple() const { return m_simple; }
    QVariantList sheet() const { return m_sheet; }
    QVariantList functions() const { return m_functions; }
    int sheetRevision() const { return m_sheetRevision; }
    QVariantMap solution() const { return m_solution; }
    QVariantMap conversion() const { return m_conversion; }
    QVariantList unitExamples() const { return m_examples; }
    QVariantList constants() const { return m_constants; }
    QVariantMap rates() const { return m_rates; }
    bool updatingRates() const { return m_updatingRates; }
    QVariantList history() const { return m_history; }
    QString startMode() const;
    QString startTab() const;
    bool demo() const;

    Q_INVOKABLE void evaluateSimple(const QString &expression);
    Q_INVOKABLE void setSheet(const QStringList &lines);
    Q_INVOKABLE void solve(const QString &equation);
    Q_INVOKABLE void convert(const QString &text);
    /** Downloads currency rates; only ever when asked. */
    Q_INVOKABLE void updateRates();
    /** Stops a calculation that is taking long. */
    Q_INVOKABLE void stop();

    Q_INVOKABLE void addHistory(const QString &expression, const QString &result);
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE QVariant setting(const QString &key, const QVariant &fallback = {}) const;
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);
    Q_INVOKABLE QStringList savedSheet() const;
    Q_INVOKABLE void saveSheet(const QStringList &lines);

  signals:
    void readyChanged();
    void degreesChanged();
    void busyChanged();
    void simpleChanged();
    void sheetChanged();
    void solutionChanged();
    void conversionChanged();
    void unitsChanged();
    void updatingRatesChanged();
    void historyChanged();
    void ratesUpdated(bool ok, const QString &message);

  private:
    // One kind of request: at most one at the worker, and the newest waiting
    struct Channel
    {
        bool inFlight = false;
        bool waiting = false;
        int sent = 0;
        std::function<void(int)> send;
        QElapsedTimer since;
    };
    void request(Channel &ch, std::function<void(int)> send);
    void finished(Channel &ch);
    void updateBusy();
    void loadHistory();
    void saveHistory() const;

    QThread m_thread;
    CalcWorker *m_worker = nullptr;
    Channel m_simpleCh, m_sheetCh, m_solveCh, m_convertCh;
    QTimer m_busyTimer;
    QSettings *m_settings = nullptr;

    bool m_ready = false, m_failed = false, m_degrees = false, m_busy = false, m_updatingRates = false;
    QVariantMap m_simple, m_solution, m_conversion, m_rates;
    QVariantList m_sheet, m_functions, m_examples, m_constants, m_history;
    ProgramMap m_programs;
    int m_sheetRevision = 0;
    QStringList m_lastLines;
    QString m_lastEquation, m_lastConversion;
};
