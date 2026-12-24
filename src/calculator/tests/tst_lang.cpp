// The Calculator's Programs: tests of the language (calclang). Arithmetic and
// its order, ranges, picking and growing by place, number-by-number versus
// matrix operators, if/for/while/switch, functions (several answers,
// recursion), what gets printed, every mistake with its line, plot styles,
// the stop flag and the time limit, the limits, and the examples.
//
//   ninja zirah-calculator-tests && QT_QPA_PLATFORM=offscreen ./calculator/zirah-calculator-tests
#include "lang.h"

#include <QElapsedTimer>
#include <QTest>

#include <atomic>
#include <chrono>
#include <thread>

using namespace calclang;

namespace {

QString joined(const Result &r) { return r.output.join(QLatin1Char('\n')); }

const Variable *findVar(const Result &r, const QString &name)
{
    for (const Variable &v : r.variables)
        if (v.name == name)
            return &v;
    return nullptr;
}

const QString kSquares = QStringLiteral(
    "% Squares, their sum, and a fading wave\n"
    "function s = sumsq(v)\n"
    "  s = 0;\n"
    "  for k = 1:numel(v)\n"
    "    s = s + v(k)^2;\n"
    "  end\n"
    "end\n"
    "\n"
    "v = [3 4 12];\n"
    "total = sumsq(v)\n"
    "x = linspace(0, 4*pi, 200);\n"
    "y = sin(x) .* exp(-x/5);\n"
    "plot(x, y, \"red\")\n"
    "if total > 100\n"
    "  disp(\"a big total\")\n"
    "end\n");

} // namespace

class LangTest : public QObject
{
    Q_OBJECT

    // runs program, then shows expr with mat2str (15 digits); "" on a mistake
    static QString valueOf(const QString &program, const QString &expr, QString *error = nullptr)
    {
        Interpreter in;
        const Result r = in.run(program + QStringLiteral("\ndisp(mat2str(") + expr + QStringLiteral("))\n"));
        if (!r.ok) {
            if (error)
                *error = QStringLiteral("line %1: %2").arg(r.errorLine).arg(r.error);
            return QString();
        }
        return r.output.value(r.output.size() - 1);
    }

  private slots:
    // ---- values: arithmetic, ranges, indexing, operators, built-ins ----

    void values_data()
    {
        QTest::addColumn<QString>("program");
        QTest::addColumn<QString>("expr");
        QTest::addColumn<QString>("expected");
        auto row = [](const char *name, const char *program, const char *expr, const char *expected) {
            QTest::newRow(name) << QString::fromUtf8(program) << QString::fromUtf8(expr) << QString::fromUtf8(expected);
        };
        // arithmetic and its order
        row("precedence", "", "1 + 2 * 3", "7");
        row("parens", "", "(1 + 2) * 3", "9");
        row("power left to right", "", "2^3^2", "64");
        row("minus before power", "", "-2^2", "-4");
        row("power of minus", "", "2^-1", "0.5");
        row("subtraction order", "", "1 - 2 - 3", "-4");
        row("division order", "", "8 / 2 / 2", "2");
        row("left division", "", "2 \\ 6", "3");
        row("double minus", "", "7 - -2", "9");
        row("not", "", "~0 + 1", "2");
        row("compare below plus", "", "3 > 2 + 1", "false");
        row("and or", "", "1 < 2 & 2 < 3 | 0", "true");
        row("short circuit", "", "0 && undefinedThing", "false");
        row("short circuit or", "", "1 || undefinedThing", "true");
        row("not equal", "", "[1 != 2, 1 ~= 1]", "[true false]");
        row("literals", "", "[1e3 + .5, 1.5e-1, 5.]", "[1000.5 0.15 5]");
        row("pi", "", "pi", "3.14159265358979");
        row("e", "", "e", "2.71828182845905");
        row("inf minus inf", "", "Inf - Inf", "NaN");
        row("divide by zero", "", "[1/0, -1/0]", "[Inf -Inf]");
        row("square root of minus one", "", "sqrt(-1)", "NaN");
        row("log of minus one", "", "log(-1)", "NaN");
        row("true false", "", "true + true", "2");
        row("mod", "", "[mod(-1, 3), mod(5, -3), mod(5, 0)]", "[2 -1 5]");
        row("rem", "", "[rem(-1, 3), rem(5, 3)]", "[-1 2]");
        row("scalar expansion", "", "[1 2 3] * 2 + 1", "[3 5 7]");
        // ranges
        row("range", "", "1:5", "[1 2 3 4 5]");
        row("range down", "", "5:-2:1", "[5 3 1]");
        row("range of fractions", "", "0:0.25:1", "[0 0.25 0.5 0.75 1]");
        row("range tenths", "", "numel(0:0.1:1)", "11");
        row("empty range", "", "size(3:1)", "[1 0]");
        row("range below plus", "n = 3;", "1:n+1", "[1 2 3 4]");
        row("letters", "", "'a':'e'", "\"abcde\"");
        // indexing and growing
        row("one place", "v = [10 20 30 40];", "v(2)", "20");
        row("several places", "v = [10 20 30 40];", "v([1 3])", "[10 30]");
        row("end", "v = [10 20 30 40];", "v(end)", "40");
        row("to the end", "v = [10 20 30 40];", "v(2:end)", "[20 30 40]");
        row("end arithmetic", "v = [10 20 30 40];", "v(end-1)", "30");
        row("mask", "v = [10 20 30 40];", "v(v > 15)", "[20 30 40]");
        row("row and column", "A = [1 2; 3 4];", "A(2, 1)", "3");
        row("a column", "A = [1 2; 3 4];", "A(:, 2)", "[2;4]");
        row("a row", "A = [1 2; 3 4];", "A(2, :)", "[3 4]");
        row("all of it", "A = [1 2; 3 4];", "A(:)'", "[1 3 2 4]");
        row("end end", "A = [1 2; 3 4];", "A(end, end)", "4");
        row("one number of a matrix", "A = [1 2; 3 4];", "A(3)", "2");
        row("matrix mask", "A = [1 2; 3 4];", "A(A > 1)'", "[3 2 4]");
        row("nested end", "v = [5 6 7]; w = [1 2 3];", "v(w(end))", "7");
        row("index of an expression", "", "(10:10:50)(2)", "20");
        row("grow from nothing", "v(3) = 1;", "v", "[0 0 1]");
        row("grow a row", "v = [1 2]; v(end+1) = 3;", "v", "[1 2 3]");
        row("grow a column", "v = [1; 2]; v(4) = 4;", "v", "[1;2;0;4]");
        row("grow with rows", "A = [1 2]; A(2, :) = [3 4];", "A", "[1 2;3 4]");
        row("grow both ways", "A = 1; A(2, 3) = 5;", "A", "[1 0 0;0 0 5]");
        row("column into nothing", "A = []; A(:, 1) = [1; 2; 3];", "A", "[1;2;3]");
        row("set by mask", "v = 1:5; v(v > 2) = 0;", "v", "[1 2 0 0 0]");
        row("set a range", "v = zeros(1, 5); v(2:3) = [7 8];", "v", "[0 7 8 0 0]");
        row("set every place", "A = zeros(2); A(:) = 1:4;", "A", "[1 3;2 4]");
        row("delete one", "v = 1:5; v(2) = [];", "v", "[1 3 4 5]");
        row("delete several", "v = 1:5; v([1 end]) = [];", "v", "[2 3 4]");
        row("delete a column", "A = [1 2; 3 4]; A(:, 1) = [];", "A", "[2;4]");
        row("delete a row", "A = [1 2; 3 4]; A(1, :) = [];", "A", "[3 4]");
        row("copies are separate", "a = [1 2 3]; b = a; b(1) = 9;", "[a b]", "[1 2 3 9 2 3]");
        row("text places", "s = 'hello';", "s([1 end])", "\"ho\"");
        // number by number against matrix operators
        row("times each", "", "[1 2 3] .* [4 5 6]", "[4 10 18]");
        row("matrix times", "", "[1 2; 3 4] * [1; 1]", "[3;7]");
        row("power each", "", "[1 2; 3 4] .^ 2", "[1 4;9 16]");
        row("matrix power", "", "[1 2; 3 4] ^ 2", "[7 10;15 22]");
        row("outer product", "", "[1 2 3]' * [1 2]", "[1 2;2 4;3 6]");
        row("inner product", "", "[1 2 3] * [1 2 3]'", "14");
        row("divide each", "", "2 ./ [1 2 4]", "[2 1 0.5]");
        row("left divide each", "", "[1 2 4] .\\ 2", "[2 1 0.5]");
        row("solve", "", "round(([1 2; 3 4] \\ [5; 6]) * 1e9) / 1e9", "[-4;4.5]");
        row("right divide", "", "round([1 2] / [1 2; 3 4] * 1e9) / 1e9", "[1 0]");
        row("rows and columns", "", "[1 2] + [10; 20]", "[11 12;21 22]");
        row("transpose", "", "[1 2; 3 4]'", "[1 3;2 4]");
        row("dot transpose", "", "[1 2 3].'", "[1;2;3]");
        row("compare each", "", "[1 2 3] == [1 5 3]", "[true false true]");
        row("inverse power", "", "round([2 0; 0 4] ^ -1 * 100)", "[50 0;0 25]");
        // joining
        row("join rows", "a = [1 2]; b = [3 4];", "[a; b]", "[1 2;3 4]");
        row("join side by side", "a = [1; 2];", "[a a]", "[1 1;2 2]");
        row("empty is skipped", "", "[[] 1 2 []]", "[1 2]");
        row("minus as a number", "", "[1 -2]", "[1 -2]");
        row("minus as taking away", "", "[1 - 2]", "-1");
        row("transposes in a row", "a = [1 2];", "[a' a']", "[1 1;2 2]");
        row("text join", "", "['ab' \"cd\"]", "\"abcd\"");
        row("rows on lines", "A = [1 2\n3 4];", "A", "[1 2;3 4]");
        // built-ins
        row("size", "", "size(zeros(2, 3))", "[2 3]");
        row("size of one side", "", "size(ones(2, 3), 2)", "3");
        row("numel length", "", "[numel(ones(2, 3)), length(ones(2, 3))]", "[6 3]");
        row("isempty", "", "[isempty([]), isempty(1)]", "[true false]");
        row("eye", "", "eye(2)", "[1 0;0 1]");
        row("linspace", "", "linspace(0, 1, 5)", "[0 0.25 0.5 0.75 1]");
        row("linspace ends", "x = linspace(0, 4*pi, 200);", "[numel(x), x(end) == 4*pi]", "[200 1]");
        row("sum", "", "sum([1 2; 3 4])", "[4 6]");
        row("sum across", "", "sum([1 2; 3 4], 2)", "[3;7]");
        row("sum of a row", "", "sum(1:4)", "10");
        row("prod", "", "prod([1 2 3 4])", "24");
        row("cumsum", "", "cumsum([1 2 3])", "[1 3 6]");
        row("cumprod", "", "cumprod([1 2 3])", "[1 2 6]");
        row("mean median", "", "[mean([1 2 3 10]), median([3 1 10 2])]", "[4 2.5]");
        row("std var", "", "round([std([2 4 4 4 5 5 7 9]) * 1e4, var([1 2 3 4]) * 12])", "[21381 20]");
        row("max", "", "max([3 9 2])", "9");
        row("max of columns", "", "max([1 5; 7 2])", "[7 5]");
        row("max of two", "", "max([1 5 3], 4)", "[4 5 4]");
        row("min with place", "[m, i] = min([3 1 2]);", "[m i]", "[1 2]");
        row("max skips NaN", "", "max([1 NaN 3])", "3");
        row("abs sqrt exp", "", "[abs(-2), sqrt(16), exp(0)]", "[2 4 1]");
        row("logs", "", "[log(1), log2(8), log10(1000)]", "[0 3 3]");
        row("trigonometry", "", "round([sin(pi/2), cos(0), tan(pi/4), atan2(1, 1) * 4 / pi] * 1e6) / 1e6", "[1 1 1 1]");
        row("inverse trigonometry", "", "round([asin(1), acos(1), atan(1)] * 1e6)", "[1570796 0 785398]");
        row("hyperbolic", "", "[sinh(0), cosh(0), tanh(0)]", "[0 1 0]");
        row("rounding", "", "[floor(-1.5), ceil(-1.5), round(-1.5), fix(-1.5), round(2.5)]", "[-2 -1 -2 -1 3]");
        row("round to places", "", "round(pi, 2)", "3.14");
        row("sign", "", "sign([-3 0 2])", "[-1 0 1]");
        row("sort", "", "sort([3 1 2])", "[1 2 3]");
        row("sort down with places", "[s, i] = sort([3 1 2], 'descend');", "[s; i]", "[3 2 1;1 3 2]");
        row("find", "", "find([0 1 0 1])", "[2 4]");
        row("find rows and columns", "[r, c] = find([0 1; 1 0]);", "[r c]", "[2 1;1 2]");
        row("any all", "", "[any([0 0 1]), all([1 1 0]), any([]), all([])]", "[true false false true]");
        row("reshape", "", "reshape(1:6, 2, 3)", "[1 3 5;2 4 6]");
        row("reshape guessing", "", "reshape(1:6, [], 2)", "[1 4;2 5;3 6]");
        row("repmat", "", "repmat([1 2], 2, 2)", "[1 2 1 2;1 2 1 2]");
        row("flips", "", "[fliplr([1 2 3]); flipud([1 2 3])]", "[3 2 1;1 2 3]");
        row("diff", "", "diff([1 4 9 16])", "[3 5 7]");
        row("dot cross", "", "[dot([1 2 3], [4 5 6]), cross([1 0 0], [0 1 0])]", "[32 0 0 1]");
        row("norm", "", "[norm([3 4]), norm([1 -2 3], 1), norm([1 -2 3], Inf)]", "[5 6 3]");
        row("matrix norm", "", "round(norm([3 0; 0 4]) * 1e9)", "4000000000");
        row("inv", "", "inv([2 0; 0 4])", "[0.5 0;0 0.25]");
        row("det", "", "round(det([4 -2 1; 3 6 -4; 2 1 8]))", "263");
        row("trace", "", "trace([1 2; 3 4])", "5");
        row("transpose function", "", "transpose([1 2])", "[1;2]");
        row("kron", "", "kron([1 2], [1; 1])", "[1 2;1 2]");
        row("isprime", "", "isprime([1 2 9 97])", "[false true false true]");
        row("big prime", "", "isprime(2^31 - 1)", "true");
        row("primes", "", "primes(20)", "[2 3 5 7 11 13 17 19]");
        row("factorial", "", "factorial([0 5])", "[1 120]");
        row("nchoosek", "", "nchoosek(5, 2)", "10");
        row("gcd lcm", "", "[gcd(12, 18), lcm(4, 6)]", "[6 12]");
        row("nthroot", "", "nthroot(-8, 3)", "-2");
        row("isnan isinf", "", "[isnan(NaN), isinf(-Inf), isnan(1)]", "[true true false]");
        row("isequal", "", "[isequal([1 2], [1 2]), isequal(1, 2)]", "[true false]");
        row("strcmp", "", "[strcmp('ab', \"ab\"), strcmp('ab', 'abc')]", "[true false]");
        row("isnumeric ischar", "", "[isnumeric(1), ischar('a'), isnumeric('a')]", "[true true false]");
        row("text functions", "", "upper(strcat('ab', \"cd\"))", "\"ABCD\"");
        row("lower", "", "lower('ABC')", "\"abc\"");
        row("num2str", "", "[num2str(pi), ' ', num2str(42), ' ', num2str(2.5)]", "\"3.1416 42 2.5\"");
        row("sprintf", "", "sprintf('%d-%d;', [1 2 3 4])", "\"1-2;3-4;\"");
        row("sprintf widths", "", "sprintf('[%5.2f|%-4d|%s]', pi, 7, 'ok')", "\"[ 3.14|7   |ok]\"");
        row("sprintf whole as d", "", "sprintf('%d', 1.5)", "\"1.5\"");
        row("mat2str", "", "mat2str([1 2; 3 4])", "\"[1 2;3 4]\"");
        row("char double", "", "[double('A'), double(char(66))]", "[65 66]");
        row("ones zeros", "", "[ones(1, 2) zeros(1, 2)]", "[1 1 0 0]");
        row("zeros of a size", "", "size(zeros([2 3]))", "[2 3]");
        row("rand in range", "r = rand(1, 1000);", "[all(r >= 0 & r < 1), size(r)]", "[1 1 1000]");
        row("randi in range", "r = randi(6, 1, 500);", "[min(r) >= 1, max(r) <= 6, all(r == round(r))]", "[true true true]");
        row("switch", "x = 2; y = 0;\nswitch x\n  case 1\n    y = 10;\n  case {2, 3}\n    y = 20;\n  otherwise\n    y = 30;\nend", "y", "20");
        row("switch text", "x = 'b'; y = 0;\nswitch x\n  case 'a', y = 1;\n  case 'b', y = 2;\nend", "y", "2");
        row("switch otherwise", "y = 0;\nswitch 9\n  case 1, y = 1;\n  otherwise, y = 3;\nend", "y", "3");
        // comments and lines
        row("comments", "x = 1; % a comment\ny = 2; # another\n%{\nx = 100;\n%}\n", "x + y", "3");
        row("continued line", "x = 1 + ...\n  2;", "x", "3");
        row("quotes in text", "", "['it''s' \" \"\"ok\"\"\"]", "\"it's \"ok\"\"");
        row("line breaks in text", "", "double(\"a\\nb\")", "[97 10 98]");
    }

    void values()
    {
        QFETCH(QString, program);
        QFETCH(QString, expr);
        QFETCH(QString, expected);
        QString error;
        const QString got = valueOf(program, expr, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(got, expected);
    }

    // ---- statements ----

    void control()
    {
        QCOMPARE(valueOf(QStringLiteral("x = 5;\nif x > 3\n  y = 1;\nelseif x > 1\n  y = 2;\nelse\n  y = 3;\nend"), QStringLiteral("y")), QStringLiteral("1"));
        QCOMPARE(valueOf(QStringLiteral("x = 2;\nif x > 3\n  y = 1;\nelseif x > 1\n  y = 2;\nelse\n  y = 3;\nend"), QStringLiteral("y")), QStringLiteral("2"));
        QCOMPARE(valueOf(QStringLiteral("x = 0;\nif x > 3, y = 1; elseif x > 1, y = 2; else, y = 3; end"), QStringLiteral("y")), QStringLiteral("3"));
        QCOMPARE(valueOf(QStringLiteral("x = 0;\nif x, y = 1; else if x == 0, y = 4; end, end"), QStringLiteral("y")), QStringLiteral("4"));
        QCOMPARE(valueOf(QStringLiteral("s = 0;\nfor k = 1:10\n  s = s + k;\nend"), QStringLiteral("[s k]")), QStringLiteral("[55 10]"));
        QCOMPARE(valueOf(QStringLiteral("s = [];\nfor c = [1 2; 3 4]\n  s = [s; c'];\nend"), QStringLiteral("s")), QStringLiteral("[1 3;2 4]"));
        QCOMPARE(valueOf(QStringLiteral("s = 0;\nfor k = [5 6 7], s = s + k; end"), QStringLiteral("s")), QStringLiteral("18"));
        QCOMPARE(valueOf(QStringLiteral("n = 0;\nfor k = 1:0\n  n = n + 1;\nend"), QStringLiteral("n")), QStringLiteral("0"));
        QCOMPARE(valueOf(QStringLiteral("k = 0;\nwhile true\n  k = k + 1;\n  if k >= 4\n    break;\n  end\nend"), QStringLiteral("k")), QStringLiteral("4"));
        QCOMPARE(valueOf(QStringLiteral("s = 0;\nfor k = 1:10\n  if mod(k, 2) == 0, continue; end\n  s = s + k;\nend"), QStringLiteral("s")), QStringLiteral("25"));
        QCOMPARE(valueOf(QStringLiteral("hits = 0;\nfor i = 1:3\n  for j = 1:3\n    if j > i, break; end\n    hits = hits + 1;\n  end\nend"), QStringLiteral("hits")), QStringLiteral("6"));
        QCOMPARE(valueOf(QStringLiteral("k = 10;\nwhile k > 0, k = k - 3; end"), QStringLiteral("k")), QStringLiteral("-2"));
        QCOMPARE(valueOf(QStringLiteral("for (k = 1:3)\n  x = k;\nendfor\nwhile false\nendwhile\nif true\n  y = 1;\nendif"), QStringLiteral("[x y]")), QStringLiteral("[3 1]"));
        // a return at the top ends the program quietly
        Interpreter in;
        Result r = in.run(QStringLiteral("x = 1;\nreturn\nx = 2;"));
        QVERIFY(r.ok);
        QCOMPARE(findVar(r, QStringLiteral("x"))->preview, QStringLiteral("1"));
        // if [] is false, a matrix is true only when every number is
        QCOMPARE(valueOf(QStringLiteral("y = 0;\nif [], y = 1; end\nif [1 1], y = y + 2; end\nif [1 0], y = y + 4; end"), QStringLiteral("y")), QStringLiteral("2"));
    }

    void functions()
    {
        // several answers
        QCOMPARE(valueOf(QStringLiteral("function [s, p] = sp(a, b)\n  s = a + b;\n  p = a * b;\nend\n[x, y] = sp(3, 4);"), QStringLiteral("[x y]")), QStringLiteral("[7 12]"));
        // only the first when one is asked for, ~ skips one
        QCOMPARE(valueOf(QStringLiteral("function [s, p] = sp(a, b)\n  s = a + b;\n  p = a * b;\nend\nx = sp(3, 4);\n[~, y] = sp(3, 4);"), QStringLiteral("[x y]")), QStringLiteral("[7 12]"));
        // recursion
        QCOMPARE(valueOf(QStringLiteral("function r = fact(n)\n  if n <= 1\n    r = 1;\n  else\n    r = n * fact(n - 1);\n  end\nend\nx = fact(10);"), QStringLiteral("x")), QStringLiteral("3628800"));
        QCOMPARE(valueOf(QStringLiteral("x = fib(20);\nfunction r = fib(n)\n  if n < 2\n    r = n;\n  else\n    r = fib(n-1) + fib(n-2);\n  end\nend"), QStringLiteral("x")), QStringLiteral("6765"));
        // fewer values: nargin
        QCOMPARE(valueOf(QStringLiteral("function r = f(a, b)\n  if nargin < 2\n    b = 10;\n  end\n  r = a + b;\nend\nx = [f(1), f(1, 2)];"), QStringLiteral("x")), QStringLiteral("[11 3]"));
        // no answer, own scope, return inside
        Interpreter in;
        Result r = in.run(QStringLiteral("function hello(name)\n  printf(\"hi %s\\n\", name);\n  return\n  disp(\"never\")\nend\nx = 5;\nhello(\"you\")\n"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.output, QStringList{QStringLiteral("hi you")});
        QVERIFY(!findVar(r, QStringLiteral("name")));
        r = in.run(QStringLiteral("x = 5;\nfunction r = peek()\n  r = x;\nend\ny = peek();"));
        QVERIFY(!r.ok);
        QCOMPARE(r.errorLine, 3);
        QCOMPARE(r.error, QStringLiteral("x isn't defined yet. (In peek, called on line 5.)"));
        // a function as a statement shows its answer as ans
        r = in.run(QStringLiteral("function r = twice(a)\n  r = 2 * a;\nend\ntwice(4)"));
        QCOMPARE(r.output, QStringList{QStringLiteral("ans = 8")});
        // endfunction
        QCOMPARE(valueOf(QStringLiteral("function r = one()\n  r = 1;\nendfunction\nx = one();"), QStringLiteral("x")), QStringLiteral("1"));
        // a variable wins over a function of the same name, then the function is back
        QCOMPARE(valueOf(QStringLiteral("sum = [4 5 6];\na = sum(2);\nclear sum\nb = sum([1 2]);"), QStringLiteral("[a b]")), QStringLiteral("[5 3]"));
    }

    // ---- printing ----

    void printing()
    {
        Interpreter in;
        auto out = [&](const QString &program) { return in.run(program).output; };
        QCOMPARE(out(QStringLiteral("x = 5")), QStringList{QStringLiteral("x = 5")});
        QCOMPARE(out(QStringLiteral("x = 1/3")), QStringList{QStringLiteral("x = 0.3333")});
        QCOMPARE(out(QStringLiteral("x = 100/3")), QStringList{QStringLiteral("x = 33.333")});
        QCOMPARE(out(QStringLiteral("x = -0.5")), QStringList{QStringLiteral("x = -0.5")});
        QCOMPARE(out(QStringLiteral("x = 1e20")), QStringList{QStringLiteral("x = 1e+20")});
        QCOMPARE(out(QStringLiteral("x = 123456789")), QStringList{QStringLiteral("x = 123456789")});
        QCOMPARE(out(QStringLiteral("x = 1.5e-7")), QStringList{QStringLiteral("x = 1.5e-07")});
        QCOMPARE(out(QStringLiteral("x = [1/0 -1/0 0/0]")), (QStringList{QStringLiteral("x ="), QStringLiteral("    Inf   -Inf    NaN")}));
        QCOMPARE(out(QStringLiteral("A = [1 2; 3 4]")), (QStringList{QStringLiteral("A ="), QStringLiteral("    1    2"), QStringLiteral("    3    4")}));
        QCOMPARE(out(QStringLiteral("A = [-1 2; 3 40]")), (QStringList{QStringLiteral("A ="), QStringLiteral("    -1     2"), QStringLiteral("     3    40")}));
        QCOMPARE(out(QStringLiteral("v = [0.5 0.25]")), (QStringList{QStringLiteral("v ="), QStringLiteral("    0.50    0.25")}));
        QCOMPARE(out(QStringLiteral("c = [1; 2]")), (QStringList{QStringLiteral("c ="), QStringLiteral("    1"), QStringLiteral("    2")}));
        QCOMPARE(out(QStringLiteral("1 + 1")), QStringList{QStringLiteral("ans = 2")});
        QCOMPARE(out(QStringLiteral("x = 3; x")), QStringList{QStringLiteral("x = 3")});
        QCOMPARE(out(QStringLiteral("s = \"hello\"")), QStringList{QStringLiteral("s = hello")});
        QCOMPARE(out(QStringLiteral("e = []")), QStringList{QStringLiteral("e = []")});
        QCOMPARE(out(QStringLiteral("b = 3 > 2")), QStringList{QStringLiteral("b = 1")});
        QCOMPARE(out(QStringLiteral("x = 1; y = 2, z = 3;")), QStringList{QStringLiteral("y = 2")});
        QCOMPARE(out(QStringLiteral("v = [1 2 3]; v(2) = 7")), (QStringList{QStringLiteral("v ="), QStringLiteral("    1    7    3")}));
        QCOMPARE(out(QStringLiteral("[r, c] = size(ones(2, 3))")), (QStringList{QStringLiteral("r = 2"), QStringLiteral("c = 3")}));
        QCOMPARE(out(QStringLiteral("disp([1 2]); disp(\"two\"); disp(pi)")), (QStringList{QStringLiteral("    1    2"), QStringLiteral("two"), QStringLiteral("3.1416")}));
        QCOMPARE(out(QStringLiteral("printf(\"%d apples\\n\", 3); printf(\"a\"); printf(\"b\\n\"); fprintf(\"%s\\n\", \"done\")")),
                 (QStringList{QStringLiteral("3 apples"), QStringLiteral("ab"), QStringLiteral("done")}));
        QCOMPARE(out(QStringLiteral("printf(\"no newline\")")), QStringList{QStringLiteral("no newline")});
        QCOMPARE(out(QStringLiteral("format long\nx = pi\nformat short\ny = pi")), (QStringList{QStringLiteral("x = 3.141592653589793"), QStringLiteral("y = 3.1416")}));
        QCOMPARE(out(QStringLiteral("x = 5, clc, y = 6")), QStringList{QStringLiteral("y = 6")});
        // wide rows come in pieces
        const QStringList wide = out(QStringLiteral("v = 1:20"));
        QCOMPARE(wide.value(0), QStringLiteral("v ="));
        QCOMPARE(wide.value(1), QStringLiteral(" Columns 1 to 13:"));
        QVERIFY(wide.value(2).startsWith(QStringLiteral("     1     2")));
        QCOMPARE(wide.value(3), QStringLiteral(" Columns 14 to 20:"));
        // the picture: a run, then two >> lines in the kept workspace
        const Result run = in.run(kSquares);
        QVERIFY2(run.ok, qPrintable(run.error));
        QCOMPARE(run.output, (QStringList{QStringLiteral("total = 169"), QStringLiteral("a big total")}));
        QCOMPARE(in.command(QStringLiteral("v * 2")).output, (QStringList{QStringLiteral("ans ="), QStringLiteral("     6     8    24")}));
        QCOMPARE(in.command(QStringLiteral("A = [1 2; 3 4]")).output, (QStringList{QStringLiteral("A ="), QStringLiteral("    1    2"), QStringLiteral("    3    4")}));
    }

    void variables()
    {
        Interpreter in;
        const Result r = in.run(kSquares);
        QVERIFY(r.ok);
        QStringList names;
        for (const Variable &v : r.variables)
            names << v.name;
        QCOMPARE(names, (QStringList{QStringLiteral("total"), QStringLiteral("v"), QStringLiteral("x"), QStringLiteral("y")}));
        const Variable *v = findVar(r, QStringLiteral("v"));
        QCOMPARE(v->rows, 1);
        QCOMPARE(v->cols, 3);
        QCOMPARE(v->kind, QStringLiteral("matrix"));
        QCOMPARE(v->preview, QStringLiteral("[3 4 12]"));
        QCOMPARE(findVar(r, QStringLiteral("total"))->kind, QStringLiteral("number"));
        QCOMPARE(findVar(r, QStringLiteral("total"))->preview, QStringLiteral("169"));
        QCOMPARE(findVar(r, QStringLiteral("x"))->preview, QStringLiteral("0 … 12.57"));
        QCOMPARE(findVar(r, QStringLiteral("x"))->cols, 200);
        const Result c = in.command(QStringLiteral("A = [1 2; 3 4]; s = 'hi'; B = 1;"));
        QCOMPARE(findVar(c, QStringLiteral("A"))->preview, QStringLiteral("[1 2; 3 4]"));
        QCOMPARE(findVar(c, QStringLiteral("s"))->kind, QStringLiteral("text"));
        QCOMPARE(findVar(c, QStringLiteral("s"))->preview, QStringLiteral("\"hi\""));
        names.clear();
        for (const Variable &x : c.variables)
            names << x.name;
        QCOMPARE(names, (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("s"), QStringLiteral("total"),
                                     QStringLiteral("v"), QStringLiteral("x"), QStringLiteral("y")}));
    }

    void keptWorkspace()
    {
        Interpreter in;
        QVERIFY(in.run(kSquares).ok);
        // functions of the last run stay callable, variables stay
        Result r = in.command(QStringLiteral("sumsq([1 2]) + total"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.output, QStringList{QStringLiteral("ans = 174")});
        QVERIFY(findVar(r, QStringLiteral("ans")));
        // a mistake on the >> line is on its line 1
        r = in.command(QStringLiteral("nothing + 1"));
        QVERIFY(!r.ok);
        QCOMPARE(r.errorLine, 1);
        QCOMPARE(r.error, QStringLiteral("nothing isn't defined yet."));
        QVERIFY(findVar(r, QStringLiteral("total")));
        // the figure stays, hold carries over between lines
        r = in.command(QStringLiteral("hold on"));
        r = in.command(QStringLiteral("plot([1 2], [3 4])"));
        QCOMPARE(r.figures.size(), 1);
        QCOMPARE(r.figures.last().series.size(), 2);
        // a new run starts afresh
        r = in.run(QStringLiteral("a = 1;"));
        QCOMPARE(r.variables.size(), 1);
        QVERIFY(r.figures.isEmpty());
        r = in.command(QStringLiteral("sumsq(2)"));
        QVERIFY(!r.ok);
        QCOMPARE(r.error, QStringLiteral("sumsq isn't defined yet."));
        in.clear();
        r = in.command(QStringLiteral("a"));
        QCOMPARE(r.error, QStringLiteral("a isn't defined yet."));
        // the same random numbers on every run
        const QString one = valueOf(QStringLiteral("r = rand(1, 3);"), QStringLiteral("r"));
        QCOMPARE(valueOf(QStringLiteral("r = rand(1, 3);"), QStringLiteral("r")), one);
    }

    // ---- mistakes: plain words and the right line ----

    void errors_data()
    {
        QTest::addColumn<QString>("program");
        QTest::addColumn<int>("line");
        QTest::addColumn<QString>("message");
        auto row = [](const char *name, const char *program, int line, const char *message) {
            QTest::newRow(name) << QString::fromUtf8(program) << line << QString::fromUtf8(message);
        };
        row("not defined", "x = 1;\ny = z + 1", 2, "z isn't defined yet.");
        row("too many asked for", "v = [3 4 12];\nw = 1;\ntotal = sum(v(1:4))", 3, "v(1:4) asks for 4 numbers, but v has only 3.");
        row("past the end", "v = [1 2 3];\nv(5)", 2, "v(5) asks for number 5, but v has only 3.");
        row("not the same size", "a = 1;\nb = [1 2] .* [1 2 3]", 2, "[1 2] and [1 2 3] aren't the same size, so .* can't pair them up.");
        row("plus sizes", "a = [1 2];\nb = [1; 2; 3];\nc = a(:) + b", 3, "a(:) and b aren't the same size, so + can't pair them up.");
        row("if with no end", "x = 1;\nif x > 0\n  disp(1)\n", 2, "This if has no end.");
        row("for with no end", "for k = 1:3\n  disp(k)", 1, "This for has no end.");
        row("while with no end", "x = 1;\n\nwhile x < 3\n  x = x + 1;", 3, "This while has no end.");
        row("function with no end", "function r = f(x)\n  r = x;\n", 1, "This function has no end.");
        row("too many values", "function s = sumsq(v)\n  s = sum(v .^ 2);\nend\n\nt = sumsq(1, 2)", 5, "sumsq needs 1 value, but it was given 2.");
        row("built-in values", "x = 1;\ny = sin(1, 2)", 2, "sin needs 1 value, but it was given 2.");
        row("built-in range of values", "y = linspace(1)", 1, "linspace needs 2 to 3 values, but it was given 1.");
        row("place zero", "v = 1:3;\nv(0)", 2, "v(0) asks for place 0, but places are whole numbers from 1 up.");
        row("place fraction", "v = 1:3;\nv(1.5) = 2", 2, "v(1.5) asks for place 1.5, but places are whole numbers from 1 up.");
        row("row past the end", "A = [1 2; 3 4];\nA(3, 1)", 2, "A(3, 1) asks for row 3, but the rows of A stop at 2.");
        row("column past the end", "A = [1 2; 3 4];\nA(1, 3)", 2, "A(1, 3) asks for column 3, but the columns of A stop at 2.");
        row("room", "v = zeros(1, 3);\nv(1:2) = [1 2 3]", 2, "v(1:2) has room for 2 numbers, but 3 were given.");
        row("matrix times", "A = [1 2; 3 4];\nB = A * [1 2 3]", 2, "A is 2×2 and [1 2 3] is 1×3, so A * [1 2 3] can't be worked out. To multiply number by number, use .* instead.");
        row("rows of a matrix", "x = [1 2; 3 4 5]", 1, "[1 2; 3 4 5] can't be built: its rows have 2 and 3 numbers.");
        row("parts of a row", "x = [[1; 2] [1; 2; 3]]", 1, "[[1; 2] [1; 2; 3]] can't be built: its parts have 2 and 3 rows.");
        row("unclosed (", "x = 1;\ny = (1 + 2", 2, "This ( has no matching ).");
        row("unclosed [", "y = [1 2", 1, "This [ has no matching ].");
        row("missing after", "y = 3 +", 1, "Something is missing after +.");
        row("can't go here", "y = 3 4", 1, "4 can't go here.");
        row("single =", "x = 1;\nif x = 1, end", 2, "To compare, use ==. A single = stores a value.");
        row("stray end", "x = 1;\nend", 2, "This end has nothing to close.");
        row("stray else", "else", 1, "This else has no if before it.");
        row("wrong end", "for k = 1:3\n  disp(k)\nendwhile", 3, "This endwhile doesn't fit the for on line 1.");
        row("no closing quote", "x = 1;\ns = \"abc", 2, "This text has no closing quote.");
        row("number then name", "x = 2pi", 1, "Put * between 2 and pi to multiply them.");
        row("complex", "x = 3i", 1, "Programs work with real numbers only, so 3i can't be used.");
        row("odd character", "x = 1 $ 2", 1, "The character $ can't be used here.");
        row("break outside a loop", "x = 1;\nbreak", 2, "break only works inside a for or while loop.");
        row("two functions", "function a = g()\n  a = 1;\nend\nfunction a = g()\n  a = 2;\nend", 4, "There are two functions called g (lines 1 and 4).");
        row("nested function", "function a = g()\n  function b = h()\n  end\nend", 2, "A function can't be made inside another one. Close the first with end.");
        row("not a name on the left", "3 = x", 1, "Only a name can go on the left of =, like x = 5.");
        row("deep recursion", "function r = f(n)\n  r = f(n + 1);\nend\nf(1)", 2, "f went more than 200 calls deep, so it was stopped. Does it call itself with no way out? (In f, called on line 4.)");
        row("no answer set", "function r = f()\n  x = 1;\nend\ny = f();", 4, "f didn't give r a value.");
        row("too many answers", "function r = f()\n  r = 1;\nend\n[a, b] = f();", 4, "f gives only one answer, but 2 were asked for.");
        row("nothing to store", "x = disp(1)", 1, "disp(1) doesn't give back a value, so nothing can be stored in x.");
        row("in a function", "function s = sumsq(v)\n  s = v(5);\nend\nt = sumsq([1 2])", 2, "v(5) asks for number 5, but v has only 2. (In sumsq, called on line 4.)");
        row("NaN condition", "if NaN, end", 1, "This condition is NaN (not a number), so it is neither true nor false.");
        row("square power", "x = [1 2 3] ^ 2", 1, "Only a square matrix can be raised to a power with ^; to raise each number, use .^ instead.");
        row("inv not square", "inv([1 2 3])", 1, "inv needs a square matrix, but this one is 1×3.");
        row("reshape", "reshape(1:6, 4, 2)", 1, "reshape can't turn 6 numbers into 4×2.");
        row("delete a piece", "A = magicSquare();\nfunction m = magicSquare()\n  m = [8 1 6; 3 5 7; 4 9 2];\nend\nA(1, 2) = [];", 5, "Only whole rows or columns can be taken out of a matrix, like A(2, :) = [].");
        row("own error", "x = 1;\nerror(\"Too few: %d\", 2)", 2, "Too few: 2");
        row("one matrix too big", "x = zeros(1e4)", 1, "That needs 100000000 numbers in one matrix, but the most is 10 million.");
        row("range too big", "x = 1:2e7;", 1, "That needs 20000000 numbers in one matrix, but the most is 10 million.");
        row("too many in all", "a = zeros(5e6, 1); b = a + 1; c = b + 1; d = c + 1; e = d + 1;\nf = e + 1; g = f + 1; h = g + 1; i = h + 1; j = i + 1; k = j + 1;", 2, "That needs more numbers than a program may hold in all (50 million).");
        row("anonymous functions", "f = @(x) x.^2", 1, "Functions made with @ aren't part of Programs; write function … end instead.");
        row("plot lengths", "plot(1:3, 1:4)", 1, "plot needs x and y of the same length, but they have 3 and 4 numbers.");
        row("plot style", "x = 1:3;\nplot(x, x, \"zz\")", 2, "plot doesn't understand the style zz.");
        row("plot colour", "plot(1:3, \"Color\", \"teal\")", 1, "plot doesn't know the colour teal. It knows red, green, blue, orange, purple, cyan, magenta, yellow and ink.");
        row("too many figures", "for k = 1:21\n  figure\nend", 2, "A program can draw at most 20 figures.");
        row("too many lines", "hold on\nfor k = 1:21\n  plot([1 2], [k k])\nend", 3, "A figure can hold at most 20 lines.");
    }

    void errors()
    {
        QFETCH(QString, program);
        QFETCH(int, line);
        QFETCH(QString, message);
        Interpreter in;
        const Result r = in.run(program);
        QVERIFY(!r.ok);
        QVERIFY(!r.stopped);
        QCOMPARE(r.error, message);
        QCOMPARE(r.errorLine, line);
        QVERIFY(r.errorColumn >= 1);
    }

    void errorKeepsWhatRan()
    {
        // the picture: line 10 is wrong, lines 1-9 ran
        QString program = kSquares;
        program.replace(QStringLiteral("total = sumsq(v)"), QStringLiteral("total = sumsq(v(1:4))"));
        Interpreter in;
        const Result r = in.run(program);
        QVERIFY(!r.ok);
        QCOMPARE(r.errorLine, 10);
        QCOMPARE(r.errorColumn, 15);
        QCOMPARE(r.error, QStringLiteral("v(1:4) asks for 4 numbers, but v has only 3."));
        QCOMPARE(r.variables.size(), 1);
        QCOMPARE(r.variables[0].name, QStringLiteral("v"));
        QVERIFY(r.output.isEmpty());
        QVERIFY(r.figures.isEmpty());
    }

    // ---- plots ----

    void plotStyles_data()
    {
        QTest::addColumn<QString>("style");
        QTest::addColumn<QString>("colour");
        QTest::addColumn<int>("dash");
        QTest::addColumn<bool>("line");
        QTest::addColumn<QString>("marker");
        auto row = [](const char *style, const char *colour, int dash, bool line, const char *marker) {
            QTest::newRow(style) << QString::fromUtf8(style) << QString::fromUtf8(colour) << dash << line << QString::fromUtf8(marker);
        };
        row("red", "#B3261E", 0, true, "");
        row("green", "#1B6E20", 0, true, "");
        row("blue", "#1D4ED8", 0, true, "");
        row("orange", "#C2410C", 0, true, "");
        row("purple", "#6D28D9", 0, true, "");
        row("cyan", "#0E7490", 0, true, "");
        row("magenta", "#A21CAF", 0, true, "");
        row("yellow", "#A16207", 0, true, "");
        row("black", "", 0, true, "");
        row("ink", "", 0, true, "");
        row("Red", "#B3261E", 0, true, "");
        row("r", "#B3261E", 0, true, "");
        row("k", "", 0, true, "");
        row("-", "", 0, true, "");
        row("--", "", 1, true, "");
        row(":", "", 2, true, "");
        row("-.", "", 3, true, "");
        row("o", "", 0, false, "o");
        row(".", "", 0, false, ".");
        row("x", "", 0, false, "x");
        row("*", "", 0, false, "*");
        row("+", "", 0, false, "+");
        row("s", "", 0, false, "s");
        row("r--o", "#B3261E", 1, true, "o");
        row("b:", "#1D4ED8", 2, true, "");
        row("g-.x", "#1B6E20", 3, true, "x");
        row("mo", "#A21CAF", 0, false, "o");
        row("#12ab9C", "#12AB9C", 0, true, "");
    }

    void plotStyles()
    {
        QFETCH(QString, style);
        QFETCH(QString, colour);
        QFETCH(int, dash);
        QFETCH(bool, line);
        QFETCH(QString, marker);
        Interpreter in;
        const Result r = in.run(QStringLiteral("plot([1 2 3], [4 5 6], \"%1\")").arg(style));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.figures.size(), 1);
        QCOMPARE(r.figures[0].series.size(), 1);
        const Series &s = r.figures[0].series[0];
        QCOMPARE(s.colour, colour);
        QCOMPARE(s.dash, dash);
        QCOMPARE(s.line, line);
        QCOMPARE(marker.isEmpty() ? QChar() : marker[0], s.marker);
        QVERIFY(!s.bars);
        QCOMPARE(s.x, (QVector<double>{1, 2, 3}));
        QCOMPARE(s.y, (QVector<double>{4, 5, 6}));
    }

    void plots()
    {
        Interpreter in;
        // ink by default; y alone counts 1, 2, 3 along x
        Result r = in.run(QStringLiteral("plot([5 6 7])"));
        QCOMPARE(r.figures.size(), 1);
        QCOMPARE(r.figures[0].series[0].colour, QString());
        QCOMPARE(r.figures[0].series[0].x, (QVector<double>{1, 2, 3}));
        // the Code.js example: red
        r = in.run(kSquares);
        QCOMPARE(r.figures.size(), 1);
        QCOMPARE(r.figures[0].series[0].colour, QStringLiteral("#B3261E"));
        QCOMPARE(r.figures[0].series[0].x.size(), 200);
        // several pairs, settings for all, labels
        r = in.run(QStringLiteral("x = 1:3;\nplot(x, x, \"r\", x, 2*x, \"--\", \"LineWidth\", 2)\ntitle(\"T\")\nxlabel(\"X\")\nylabel(\"Y\")\nlegend(\"one\", \"two\")"));
        QVERIFY2(r.ok, qPrintable(r.error));
        const Figure &f = r.figures[0];
        QCOMPARE(f.series.size(), 2);
        QCOMPARE(f.title, QStringLiteral("T"));
        QCOMPARE(f.xLabel, QStringLiteral("X"));
        QCOMPARE(f.yLabel, QStringLiteral("Y"));
        QVERIFY(f.legend);
        QCOMPARE(f.series[0].label, QStringLiteral("one"));
        QCOMPARE(f.series[1].label, QStringLiteral("two"));
        QCOMPARE(f.series[1].dash, 1);
        QCOMPARE(f.series[1].y, (QVector<double>{2, 4, 6}));
        // Color by name, letter, [r g b] and #RRGGBB; DisplayName
        r = in.run(QStringLiteral("plot(1:2, 1:2, \"Color\", \"purple\", \"DisplayName\", \"p\")"));
        QCOMPARE(r.figures[0].series[0].colour, QStringLiteral("#6D28D9"));
        QCOMPARE(r.figures[0].series[0].label, QStringLiteral("p"));
        r = in.run(QStringLiteral("plot(1:2, 1:2, \"color\", [1 0 0.5])"));
        QCOMPARE(r.figures[0].series[0].colour, QStringLiteral("#FF0080"));
        // a new plot replaces the figure, hold on adds to it, ink lines get dashes in turn
        r = in.run(QStringLiteral("plot(1:3)\nplot(2:4)"));
        QCOMPARE(r.figures.size(), 1);
        QCOMPARE(r.figures[0].series.size(), 1);
        QCOMPARE(r.figures[0].series[0].y[0], 2.0);
        r = in.run(QStringLiteral("plot(1:3)\nhold on\nplot(2:4)\nplot(3:5, \"red\")\nplot(4:6)\nhold off"));
        QCOMPARE(r.figures[0].series.size(), 4);
        QCOMPARE(r.figures[0].series[0].dash, 0);
        QCOMPARE(r.figures[0].series[1].dash, 1);
        QCOMPARE(r.figures[0].series[2].dash, 0);
        QCOMPARE(r.figures[0].series[3].dash, 2);
        r = in.run(QStringLiteral("hold(\"on\"); plot(1:3); plot(1:3); hold(\"off\"); plot(1:3)"));
        QCOMPARE(r.figures[0].series.size(), 1);
        // a matrix: a line for each column
        r = in.run(QStringLiteral("plot([1 2 3]', [1 2; 3 4; 5 6])"));
        QCOMPARE(r.figures[0].series.size(), 2);
        QCOMPARE(r.figures[0].series[1].y, (QVector<double>{2, 4, 6}));
        // scatter and bar
        r = in.run(QStringLiteral("scatter([1 2], [3 4], \"green\")"));
        QCOMPARE(r.figures[0].series[0].line, false);
        QCOMPARE(r.figures[0].series[0].marker, QLatin1Char('o'));
        QCOMPARE(r.figures[0].series[0].colour, QStringLiteral("#1B6E20"));
        r = in.run(QStringLiteral("bar([3 1 2])"));
        QVERIFY(r.figures[0].series[0].bars);
        QCOMPARE(r.figures[0].series[0].x, (QVector<double>{1, 2, 3}));
        r = in.run(QStringLiteral("bar([10 20], [3 1], \"orange\")"));
        QCOMPARE(r.figures[0].series[0].x, (QVector<double>{10, 20}));
        QCOMPARE(r.figures[0].series[0].colour, QStringLiteral("#C2410C"));
        // figure makes another; close takes one away; the last is shown
        r = in.run(QStringLiteral("plot(1:2)\nfigure\nplot(3:4)\ntitle(\"second\")"));
        QCOMPARE(r.figures.size(), 2);
        QCOMPARE(r.figures.last().title, QStringLiteral("second"));
        r = in.run(QStringLiteral("plot(1:2)\nfigure\nplot(3:4)\nclose"));
        QCOMPARE(r.figures.size(), 1);
        r = in.run(QStringLiteral("plot(1:2)\nfigure\nclose all"));
        QVERIFY(r.figures.isEmpty());
        // legend off, title before plot is kept only until a new plot
        r = in.run(QStringLiteral("plot(1:2)\nlegend(\"a\")\nlegend off"));
        QVERIFY(!r.figures[0].legend);
        QCOMPARE(r.figures[0].series[0].label, QStringLiteral("a"));
        // grid and axis are taken
        QVERIFY(in.run(QStringLiteral("plot(1:2)\ngrid on\naxis([0 1 0 1])")).ok);
    }

    // ---- stopping ----

    void timeLimit()
    {
        Interpreter in;
        QElapsedTimer t;
        t.start();
        const Result r = in.run(QStringLiteral("k = 0;\nwhile true\n  k = k + 1;\nend"), nullptr, 300);
        QVERIFY(t.elapsed() < 3000);
        QVERIFY(!r.ok);
        QVERIFY(r.stopped);
        QCOMPARE(r.error, QStringLiteral("Stopped: it ran longer than 0.3 seconds."));
        QVERIFY(r.errorLine >= 2 && r.errorLine <= 3);
        QVERIFY(findVar(r, QStringLiteral("k")));
        // in a function, and in a long piece of arithmetic
        const Result f = in.run(QStringLiteral("function spin()\n  while 1\n  end\nend\nspin()"), nullptr, 2000);
        QVERIFY(f.stopped);
        QCOMPARE(f.error, QStringLiteral("Stopped: it ran longer than 2 seconds."));
        const Result m = in.run(QStringLiteral("A = ones(2000);\nfor k = 1:100\n  B = A * A;\nend"), nullptr, 200);
        QVERIFY(m.stopped);
        // no limit: runs to the end
        QVERIFY(in.run(QStringLiteral("s = 0; for k = 1:100000, s = s + k; end")).ok);
    }

    void stopFlag()
    {
        Interpreter in;
        std::atomic<bool> stop{false};
        std::thread later([&stop]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            stop = true;
        });
        QElapsedTimer t;
        t.start();
        const Result r = in.run(QStringLiteral("k = 0;\nwhile true\n  k = k + 1;\nend"), &stop, 0);
        later.join();
        QVERIFY(t.elapsed() < 3000);
        QVERIFY(!r.ok);
        QVERIFY(r.stopped);
        QCOMPARE(r.error, QStringLiteral("Stopped."));
        QVERIFY(r.errorLine >= 2);
        // the >> line too, and recursion
        stop = true;
        const Result c = in.command(QStringLiteral("for k = 1:10, end"), &stop);
        QVERIFY(c.stopped);
        stop = false;
        QVERIFY(in.command(QStringLiteral("for k = 1:10, end"), &stop).ok);
    }

    // ---- limits ----

    void limits()
    {
        Interpreter in;
        Result r = in.run(QStringLiteral("for k = 1:6000\n  disp(k)\nend"));
        QVERIFY(r.ok);
        QCOMPARE(r.output.size(), 5001);
        QCOMPARE(r.output.value(4999), QStringLiteral("5000"));
        QCOMPARE(r.output.last(), QStringLiteral("… and more"));
        // the numbers are given back once a run is over
        r = in.run(QStringLiteral("a = zeros(3e6, 1); b = a; b(1) = 1; c = b + 1; clear a b c\nd = zeros(9e6, 1); e = d + 1; f = e + 1; g = f + 1; h = g + 1;"));
        QVERIFY2(r.ok, qPrintable(r.error));
        r = in.run(QStringLiteral("x = zeros(1e6, 1); y = x + 1;"));
        QVERIFY2(r.ok, qPrintable(r.error));
        // 20 figures are fine
        QVERIFY(in.run(QStringLiteral("for k = 1:20\n  figure\n  plot(1:3)\nend")).figures.size() == 20);
    }

    // ---- the examples ----

    void examples()
    {
        const auto list = calclang::examples();
        QCOMPARE(list.size(), 5);
        const QStringList titles = {QStringLiteral("Squares and a fading wave"), QStringLiteral("Primes below 100"),
                                    QStringLiteral("Loan payments"), QStringLiteral("Falling ball"), QStringLiteral("Matrix basics")};
        for (int i = 0; i < list.size(); ++i) {
            QCOMPARE(list[i].first, titles[i]);
            Interpreter in;
            const Result r = in.run(list[i].second, nullptr, 10000);
            QVERIFY2(r.ok, qPrintable(QStringLiteral("%1, line %2: %3").arg(list[i].first).arg(r.errorLine).arg(r.error)));
            QVERIFY(!r.variables.isEmpty());
        }
        Interpreter in;
        Result r = in.run(list[0].second);
        QCOMPARE(r.output, (QStringList{QStringLiteral("total = 169"), QStringLiteral("a big total")}));
        QCOMPARE(r.figures.size(), 1);
        QCOMPARE(r.figures[0].series[0].colour, QStringLiteral("#B3261E"));
        QVERIFY(list[0].second.contains(QStringLiteral("plot(x, y, \"red\")")));
        r = in.run(list[1].second);
        QVERIFY(joined(r).contains(QStringLiteral("count = 25")));
        QVERIFY(joined(r).contains(QStringLiteral("same = 1")));
        QVERIFY(r.figures[0].series[0].bars);
        r = in.run(list[2].second);
        QVERIFY(joined(r).contains(QStringLiteral("payment = 386.66")));
        QCOMPARE(r.figures[0].series[0].x.size(), 60);
        r = in.run(list[3].second);
        QVERIFY(joined(r).contains(QStringLiteral("landsAt = 2.0193")));
        QCOMPARE(r.figures[0].yLabel, QStringLiteral("height (m)"));
        r = in.run(list[4].second);
        QVERIFY(joined(r).contains(QStringLiteral("d = 263")));
        QVERIFY(joined(r).contains(QStringLiteral("x =\n    1\n   -2\n    4")));
    }
};

QTEST_GUILESS_MAIN(LangTest)
#include "tst_lang.moc"
