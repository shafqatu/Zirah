// Inside the Calculator's Programs: values, the parsed program and the state
// an Interpreter keeps between runs. Only for the files in this folder.
#pragma once

#include "lang.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>

#include <cmath>
#include <memory>
#include <random>
#include <vector>

namespace calclang {

// Limits
constexpr qint64 kMaxOne = 10000000;   // numbers in one matrix
constexpr qint64 kMaxAll = 50000000;   // numbers in all, figures included
constexpr int kMaxLines = 5000;
constexpr int kMaxFigures = 20;
constexpr int kMaxSeries = 20;
constexpr int kMaxDepth = 200;
// Brackets, signs and blocks inside one another (the parser goes one level down
// for each); the stack a run leaves free at the end of its thread's, and what it
// may use when the thread can't say how much it has (25 Dec 2026)
constexpr int kMaxNesting = 200;
constexpr qint64 kStackMargin = 1024 * 1024;
constexpr qint64 kMaxStack = 2 * 1024 * 1024;

// ---- errors ----------------------------------------------------------------

// A mistake, said plainly. line/column stay 0 until the statement that was
// running fills them in.
struct Error {
    QString message;
    int line = 0, column = 0;
    QString inFunction;   // the innermost function it happened in
    int calledFrom = 0;   // the program's line that called it
};
// The stop flag or the time limit.
struct Stop {
    bool timedOut = false;
    int line = 0;
};

[[noreturn]] void fail(const QString &message);

// ---- values ----------------------------------------------------------------

struct Budget {
    qint64 live = 0;      // numbers in matrices
    qint64 plotted = 0;   // numbers in figures
};
// The budget of the interpreter running on this thread (none: not counted).
extern thread_local Budget *tBudget;

struct Buf {
    std::vector<double> d;
    Budget *budget = nullptr;
    explicit Buf(qint64 n);
    Buf(const Buf &other);
    Buf &operator=(const Buf &) = delete;
    ~Buf();
    void resize(qint64 n);
};
void checkSize(qint64 count);   // fails when one matrix would be too big

enum class Type : unsigned char { Num, Bool, Char };

// A real matrix (a number is 1×1), a logical one, or text (a row of
// characters). Column-major. One number is kept inline; more are shared
// until written to.
class Value {
  public:
    int r = 0, c = 0;
    Type t = Type::Num;

    Value() = default;
    static Value num(double x)
    {
        Value v;
        v.r = v.c = 1;
        v.s = x;
        return v;
    }
    static Value boolean(bool x)
    {
        Value v = num(x ? 1 : 0);
        v.t = Type::Bool;
        return v;
    }
    static Value make(qint64 rows, qint64 cols, Type type = Type::Num);   // zeros
    static Value text(const QString &s);
    static Value row(const std::vector<double> &xs, Type type = Type::Num);

    qint64 n() const { return qint64(r) * c; }
    bool empty() const { return r == 0 || c == 0; }
    bool scalar() const { return r == 1 && c == 1; }
    bool vector() const { return r == 1 || c == 1; }
    bool isText() const { return t == Type::Char; }
    bool isBool() const { return t == Type::Bool; }
    const double *p() const { return b ? b->d.data() : &s; }
    double *w();   // writable, no longer shared
    double operator[](qint64 i) const { return p()[i]; }
    double at(qint64 i, qint64 j) const { return p()[i + j * r]; }
    QString str() const;            // the characters, row after row
    QString rowText(int row) const;
    void reshape(int rows, int cols) { r = rows, c = cols; }   // same count
    // Grows keeping the numbers where they are (a vector getting longer, or
    // a matrix getting more columns); new places are 0.
    void grow(int rows, int cols);

  private:
    double s = 0;
    std::shared_ptr<Buf> b;
};

// ---- the parsed program ----------------------------------------------------

enum class N : unsigned char { Num, Str, Id, Colon, End, Bin, Un, Post, Range, Matrix, Index, AndAnd, OrOr };
enum Op : unsigned char {
    OAdd, OSub, OMul, ODiv, OLDiv, OPow, OEMul, OEDiv, OELDiv, OEPow,
    OLt, OLe, OGt, OGe, OEq, ONe, OAnd, OOr, ONeg, OPlus, ONot, OTrans
};
const char *opText(int op);

struct Node;
using NodeP = std::unique_ptr<Node>;
struct Node {
    N k = N::Num;
    unsigned char op = 0;
    int line = 0, col = 0;
    int b = 0, e = 0;                  // where it is in the source
    int id = -1;                       // Id: the name
    double num = 0;
    Value konst;                       // Num, Str: the value
    const QString *src = nullptr;
    std::vector<NodeP> kids;           // Bin 2; Un, Post 1; Range 2-3; Index: what, then the places
    std::vector<std::vector<NodeP>> rows;   // Matrix
    ~Node();                           // without going down the tree (parse.cpp)
};
QString snippet(const Node *n);        // its source, short

struct LValue {
    int id = -1;
    QString name;
    bool skip = false;                 // ~ in [~, i] = max(v)
    NodeP node;                        // Id or Index
};

enum class S : unsigned char { Expr, Assign, Multi, If, Switch, For, While, Break, Continue, Return, Command };
struct Stmt;
using StmtP = std::unique_ptr<Stmt>;
using Block = std::vector<StmtP>;
struct Clause {
    NodeP cond;                        // if/elseif; none: else
    std::vector<NodeP> cases;          // switch; none and no cond: otherwise
    Block body;
};
struct Stmt {
    S k = S::Expr;
    int line = 0, col = 0;
    bool print = true;
    NodeP expr;
    std::vector<LValue> lhs;
    std::vector<Clause> clauses;
    Block body;
    QString name;                      // Command: hold on, clear x …
    QStringList words;
};
struct Function {
    QString name;
    int id = -1, line = 0;
    std::vector<int> params, outs;     // -1: ~
    QStringList outNames;
    Block body;
    std::shared_ptr<const QString> source;
};
struct Names {
    QHash<QString, int> ids;
    QStringList list;
    int intern(const QString &name);
};
struct Program {
    std::shared_ptr<const QString> source;
    Block stmts;
    std::vector<std::shared_ptr<Function>> functions;
};
Program parse(const QString &text, Names &names);   // throws Error

// ---- the machine -----------------------------------------------------------

struct Scope {
    QHash<int, Value> vars;
};

struct Builtin;
struct Machine {
    Budget budget;                     // first: goes last
    Names names;
    QHash<int, std::shared_ptr<Function>> functions;
    QHash<int, const Builtin *> builtins;
    Scope workspace;
    QVector<Figure> figures;
    QVector<int> autoDash;             // per figure: lines drawn without a style
    int current = -1;
    bool hold = false;
    bool longFormat = false;
    std::mt19937_64 rng;
    int ansId = -1, narginId = -1, nargoutId = -1;
    // while running
    QStringList out;
    QString partial;
    bool outFull = false;
    const std::atomic<bool> *stop = nullptr;
    QElapsedTimer timer;
    qint64 limitMs = 0;
    unsigned ticks = 0;
    quintptr stackFloor = 0;           // the lowest the run's stack may go (Eval::checkStack)

    Machine();
    void reset();
};

enum class Flow { Next, Break, Continue, Return };
using Args = std::vector<Value>;
using Outs = std::vector<Value>;

struct Builtin {
    const char *name;
    int minIn, maxIn;                  // maxIn -1: any number
    Outs (*fn)(class Eval &, Args &, int nargout);
};
const Builtin *findBuiltin(const QString &name);

struct EndCtx {
    qint64 r, c;
    int k, n;
};

struct Idx {
    bool all = false, mask = false;
    std::vector<qint64> v;             // places, from 0
    int r = 0, c = 0;                  // the shape it was given in
};

class Eval {
  public:
    explicit Eval(Machine &m) : m(m), sc(&m.workspace) {}
    Machine &m;
    Scope *sc;
    std::vector<EndCtx> ends;
    int depth = 0;
    int line = 0, col = 0;

    Flow exec(const Block &block);
    Value eval(const Node *n);
    Outs evalMulti(const Node *n, int nargout);
    Outs call(int id, Args &args, int nargout);
    void tick();
    void at(const Node *n) { line = n->line, col = n->col; }
    void checkStack();                 // fails when the run nests deeper than its stack holds
    const QString &name(int id) const { return m.names.list.at(id); }

    // output
    void write(const QString &text);
    void print(const QString &line) { write(line + QLatin1Char('\n')); }
    void display(const QString &name, const Value &v);
    void warn(const QString &text);

    // figures
    Figure &figure();                  // the current one, made if needed

  private:
    Flow execOne(const Stmt &s);
    Outs callUser(const Function &f, Args &args, int nargout);
    Value indexValue(const Value &v, const Node *n, const QString &what);
    void toIdx(const Value &iv, Idx &ix, const Node *where);
    void assign(const LValue &lv, const Value &v);
    bool truth(const Value &v);
    bool caseMatches(const Value &v, const Value &c);
    void pushLine(const QString &line);
};

// ---- operators (ops.cpp) ---------------------------------------------------

Value binary(Eval &ev, int op, const Value &a, const Value &b, const Node *where);
Value unary(int op, const Value &a);
Value transposed(const Value &a);
Value range(const Value &a, const Value &step, const Value &b);
bool rangeCount(double a, double step, double b, qint64 &count);
Value hcat(std::vector<Value> &parts, const Node *where);
Value vcat(std::vector<Value> &rows, const Node *where);
Value matmul(Eval &ev, const Value &a, const Value &b);
Value inverse(Eval &ev, const Value &a);
double determinant(Eval &ev, const Value &a);
Value solve(Eval &ev, const Value &a, const Value &b);   // a \ b
QString sizeText(const Value &v);                          // "2×3"
double truthOf(double x);                                  // fails on NaN

// ---- indexing (eval.cpp) ---------------------------------------------------

Value indexGet(const Value &v, std::vector<Idx> &idx, const Node *where, const QString &what);
void indexSet(Value &dst, std::vector<Idx> &idx, const Value &rhs, const Node *where, bool fresh);
void indexDelete(Value &dst, std::vector<Idx> &idx, const Node *where, const QString &what);

// ---- words and numbers (format.cpp) ----------------------------------------

QStringList matrixRows(const Value &v, bool longFormat);
QString scalarText(double x, bool longFormat);
QString shortNumber(double x);          // previews: 12.57, 169, 1.2e+07
QString plainNumber(double x);          // messages: 1.5, 0, -3
QString preview(const Value &v);
QString formatText(const QString &format, const Args &args, size_t from);
QString num2str(const Value &v, const Args &args);
QString mat2str(const Value &v, int precision);

// ---- figures (figures.cpp) -------------------------------------------------

extern const Builtin kFigureBuiltins[];
extern const int kFigureBuiltinCount;

} // namespace calclang
