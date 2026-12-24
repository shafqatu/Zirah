#pragma once
// Everything that touches libqalculate. libqalculate is not thread-safe, so
// one CalcWorker owns the Calculator and lives on its own thread; the
// engine (engine.h) sends it requests and gets results back as signals.
// The synchronous functions are also used directly by --eval and --solve.
#include "program.h"

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <map>
#include <memory>
#include <string>
#include <vector>

class ExpressionItem;
class MathStructure;

class CalcWorker : public QObject
{
    Q_OBJECT

  public:
    explicit CalcWorker(QObject *parent = nullptr);
    ~CalcWorker() override;

    /** Creates the Calculator and loads its units, functions and the stored currency rates. */
    bool load();

    /** The simple keypad's sum: { expr, display, plain, error }. */
    QVariantMap simple(const QString &expression);

    struct Sheet
    {
        QVariantList lines;          // per line: { input, kind, result, note, error, name, colour }
        QVariantList functions;      // [{ name, param, colour, drawable, why }]
        ProgramMap programs;         // name → compiled function, for the graph
    };
    /** Every worksheet line, top to bottom; definitions carry down. */
    Sheet sheet(const QStringList &lines, bool degrees);

    /** { equation, steps: [{ n, math, why }], answer, approx, note, kind, error } */
    QVariantMap solve(const QString &equation, bool degrees);

    /** { input, result, error } */
    QVariantMap convert(const QString &text);

    QVariantList unitExamples();
    QVariantList constants();
    /** { date, days, canFetch } */
    QVariantMap ratesInfo();
    bool fetchRates(QString *why);

  public slots:
    void start();
    void runSimple(int id, const QString &expression);
    void runMemory(int id, const QString &expression);
    void runSheet(int id, const QStringList &lines, bool degrees);
    void runSolve(int id, const QString &equation, bool degrees);
    void runConvert(int id, const QString &text);
    void runFetchRates();

  signals:
    void started(bool ok, const QVariantList &examples, const QVariantList &constants, const QVariantMap &rates);
    void simpleDone(int id, const QVariantMap &result);
    void memoryDone(int id, const QVariantMap &result);
    void sheetDone(int id, const QVariantList &lines, const QVariantList &functions, const ProgramMap &programs);
    void solveDone(int id, const QVariantMap &result);
    void convertDone(int id, const QVariantMap &result);
    void ratesDone(bool ok, const QString &message, const QVariantList &examples, const QVariantMap &rates);

  private:
    struct Line
    {
        QVariantMap result;
        std::shared_ptr<MathStructure> value;   // what an assignment stores
    };
    struct FnDef
    {
        std::string body;                       // the formula with its parameter written as x
        std::shared_ptr<MathStructure> parsed;  // parsed once per pass, for compiling
    };

    QVariantMap evaluateLine(const QString &text, bool degrees, std::shared_ptr<MathStructure> *value = nullptr);
    void forgetDefinitions();
    ProgramPtr compile(const std::string &body, bool degrees, QString *why);
    bool compileNode(Program &p, const MathStructure &m, bool degrees, std::vector<int> &xBinding,
                     int &depth, std::vector<std::string> &inlining, QString *why);
    QString unknownName(const QString &expression) const;
    bool knownWord(const std::string &word) const;

    bool m_loaded = false;
    std::vector<ExpressionItem *> m_defs;        // the worksheet's own variables and functions
    std::map<std::string, FnDef> m_fns;
    QHash<QString, Line> m_cache;                // worksheet lines already worked out, by context
    qint64 m_ratesStamp = 0;
};
