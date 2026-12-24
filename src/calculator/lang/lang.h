// The Calculator's Programs: a small language for numbers, lists and tables
// of numbers, with if/for/while, functions and plots. Pure C++17 on QtCore
// (no libqalculate), used by the Program tab and by zirah-calculator --mcp.
// Runs on whatever thread calls it; one Interpreter must not be used by two
// threads at once.
#pragma once

#include <QChar>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <memory>

namespace calclang {

struct Series {
    QVector<double> x, y;
    QString colour;     // "" = the LCD's ink, else "#RRGGBB"
    int dash = 0;       // 0 solid 1 dashed 2 dotted 3 dash-dot
    bool line = true;
    QChar marker;       // 0, 'o' '.' 'x' '*' '+' 's'
    bool bars = false;
    QString label;
};

struct Figure {
    QString title, xLabel, yLabel;
    QVector<Series> series;
    bool legend = false;
};

struct Variable {
    QString name;
    int rows = 0, cols = 0;
    QString kind;       // "number" "matrix" "text"
    QString preview;    // short: "[3 4 12]", "169", "0 … 12.57"
};

struct Result {
    QStringList output;            // what it printed, line by line
    QVector<Variable> variables;   // the workspace afterwards, sorted by name
    QVector<Figure> figures;       // every figure drawn; the last is shown
    bool ok = true;
    bool stopped = false;
    int errorLine = 0, errorColumn = 0;
    QString error;                 // plain words, translated
};

class Interpreter {
  public:
    Interpreter();
    ~Interpreter();
    Interpreter(const Interpreter &) = delete;
    Interpreter &operator=(const Interpreter &) = delete;

    // A fresh workspace, kept afterwards.
    Result run(const QString &program, const std::atomic<bool> *stop = nullptr, int timeLimitMs = 0);
    // One line in the kept workspace (the >> line); functions of the last
    // run stay callable.
    Result command(const QString &line, const std::atomic<bool> *stop = nullptr, int timeLimitMs = 0);
    void clear();

  private:
    struct State;
    std::unique_ptr<State> d;
};

// {title (translated), program text}
QVector<QPair<QString, QString>> examples();

} // namespace calclang
