#pragma once
// The calculator for QML (singleton Calc). Sums, the worksheet, Solve and
// Units go to the libqalculate thread (worker.h); the newest answers come
// back as properties. Typing faster than answers arrive only sends the latest
// text once the current one is done, and a stale long calculation is stopped.
// Also keeps the history (~/.local/state/zirah/calculator-history.json), the
// keypad's memory and the settings (~/.config/zirah/calculator.conf).
// Programs (the Program tab) run on a thread of their own (programrun.h).
#include "lang.h"
#include "program.h"

#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QVariantMap>
#include <atomic>
#include <functional>

class CalcWorker;
class ProgramRunner;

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
    Q_PROPERTY(QString memory READ memory NOTIFY memoryChanged)           // the keypad's memory, plain ("" when empty)
    Q_PROPERTY(QVariantMap sheetColours READ sheetColours NOTIFY sheetColoursChanged)   // function name → "red" …
    // Programs: what the last run and the >> commands printed, the workspace, the figure
    Q_PROPERTY(bool programRunning READ programRunning NOTIFY programChanged)
    Q_PROPERTY(QVariantList programOutput READ programOutput NOTIFY programOutputChanged)    // [{ text, kind: in out error }]
    Q_PROPERTY(QVariantList programVariables READ programVariables NOTIFY programChanged)   // [{ name, rows, cols, kind, preview }]
    Q_PROPERTY(int programErrorLine READ programErrorLine NOTIFY programChanged)   // the run's mistake, or 0
    Q_PROPERTY(QString programError READ programError NOTIFY programChanged)
    Q_PROPERTY(QVariantMap programFigure READ programFigure NOTIFY figureChanged)  // { title, xLabel, yLabel, legend, series: [{ label, colour, dash, marker, bars, line }] }
    Q_PROPERTY(QVariantList programExamples READ programExamples CONSTANT)          // [{ title, text }]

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
    QString memory() const { return m_memory; }
    QVariantMap sheetColours() const { return m_sheetColours; }
    bool programRunning() const { return m_programRunning; }
    QVariantList programOutput() const { return m_programOutput; }
    QVariantList programVariables() const { return m_programVariables; }
    int programErrorLine() const { return m_programErrorLine; }
    QString programError() const { return m_programError; }
    QVariantMap programFigure() const;
    QVariantList programExamples() const;
    /** The figure a program drew last, for the plot; null when there's none. */
    const calclang::Figure *figure() const { return m_hasFigure ? &m_figure : nullptr; }

    /** Capitals in the person's language (Turkish i is İ): QML's toUpperCase() and
        Font.AllUppercase know no language. For the LCD's printed headings. */
    Q_INVOKABLE QString caps(const QString &text) const;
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
    /** A worksheet function's line colour on the graph: "" (the LCD's ink), red, blue, green, orange, purple. */
    Q_INVOKABLE void setLineColour(const QString &name, const QString &colour);

    /** The keypad's memory: M+ and M− add or take away a number; MC empties it. */
    Q_INVOKABLE void memoryAdd(const QString &value, bool subtract);
    Q_INVOKABLE void memoryClear();

    /** Programs: run one in a fresh workspace, or a >> command in the kept one. */
    Q_INVOKABLE void runProgram(const QString &text);
    Q_INVOKABLE void runCommand(const QString &line);
    Q_INVOKABLE void stopProgram();
    Q_INVOKABLE void clearProgramOutput();
    /** The program being written, kept across starts: { text, path } */
    Q_INVOKABLE QVariantMap savedProgram() const;
    Q_INVOKABLE void saveProgram(const QString &text, const QString &path);
    /** The desktop's file chooser for a program file: emits programFileChosen(save, path). */
    Q_INVOKABLE void chooseProgramFile(bool save, const QString &name);
    /** { ok, text, error } */
    Q_INVOKABLE QVariantMap readProgramFile(const QString &path) const;
    /** { ok, path, error }: .calc is added to a name without an ending */
    Q_INVOKABLE QVariantMap writeProgramFile(const QString &path, const QString &text) const;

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
    void memoryChanged();
    void sheetColoursChanged();
    void programChanged();
    void programOutputChanged();
    void figureChanged();
    void programFileChosen(bool save, const QString &path);

  private slots:
    void onPortalResponse(uint response, const QVariantMap &results);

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
    void writeSheet() const;
    void nextMemoryOp();
    void sendProgram();
    void programDone(int id, bool run, const calclang::Result &r);
    void appendOutput(const QStringList &lines, const QString &kind);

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

    // the keypad's memory: one sum at a time at the worker
    QString m_memory;
    QList<QPair<QString, bool>> m_memoryOps;
    bool m_memoryInFlight = false;
    int m_memoryGen = 0;

    QStringList m_sheetLines;
    QVariantMap m_sheetColours;

    // programs
    QThread m_programThread;
    ProgramRunner *m_runner = nullptr;
    std::atomic<bool> m_programStop{false};
    struct ProgramJob
    {
        bool run = true;
        QString text;
    };
    QList<ProgramJob> m_programJobs;        // waiting their turn
    int m_programSent = 0, m_programInFlight = 0;   // 0: none at the runner
    bool m_programRunning = false;
    QTimer m_programTimer;                  // "running" only once it has taken a moment
    QVariantList m_programOutput;
    QVariantList m_programVariables;
    int m_programErrorLine = 0;
    QString m_programError;
    calclang::Figure m_figure;
    bool m_hasFigure = false;
    bool m_choosingSave = false;
    QString m_choosing;
};
