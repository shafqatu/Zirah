// zirah-calculator --mcp: the Calculator as a tool for AI apps (mcp.h).
// libqalculate first: Qt's signals/slots/emit macros must not reach its headers.
#include <libqalculate/qalculate.h>

#include "lang.h"
#include "mcp.h"
#include "worker.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <deque>
#include <memory>
#include <thread>

#include <unistd.h>

namespace calcmcp {
namespace {

constexpr int kCallMs = 10 * 1000;        // each call is stopped after this
constexpr int kStuckMs = 5 * 1000;        // …and one that hasn't stopped this much later ends the server
constexpr qsizetype kLineMost = 4 * 1024 * 1024;
constexpr int kQueueMost = 16;
constexpr int kLinesMost = 100;           // calculate: worksheet lines in one call
constexpr int kLineChars = 2000;
constexpr int kProgramChars = 200 * 1024;
constexpr int kFunctionsMost = 6;
constexpr int kOutputChars = 100 * 1024;  // a program's printing, as text
constexpr int kFiguresMost = 4;           // a program's last plots, as pictures
const QStringList kVersions = {QStringLiteral("2025-11-25"), QStringLiteral("2025-06-18"), QStringLiteral("2025-03-26"),
                               QStringLiteral("2024-11-05")};

QString str(const QJsonObject &o, const char *key) { return o.value(QLatin1String(key)).toString(); }

// ---- the tools' descriptions (for AI apps: English, our own words) ---------------------

QJsonObject schema(const QJsonObject &properties, const QStringList &required)
{
    return QJsonObject{{"type", "object"}, {"properties", properties}, {"required", QJsonArray::fromStringList(required)},
                       {"additionalProperties", false}};
}

QJsonArray toolList(const QString &version)
{
    const QJsonObject degrees{{"type", "boolean"}, {"description", "Angles in degrees instead of radians (default false)"}};
    struct Tool
    {
        const char *name, *title, *description;
        QJsonObject input;
    };
    const QList<Tool> tools{
        {"calculate", "Calculate",
         "Work sums out exactly with Zirah's Calculator instead of working them out yourself. Each line is one calculation, and "
         "the lines are worked out top to bottom like a worksheet: a line such as \"price = 1284.40\" or \"f(x) = x^2 + 1\" can be "
         "used by the lines below it. It knows arithmetic (very long answers come back rounded, marked ≈), percentages (\"240 + 15%\", \"17.5% of 1284.40\"), "
         "fractions, powers and roots, trigonometry, logarithms, complex numbers (i), factorials, units (\"5 ft 11 in to cm\", "
         "\"3 m + 40 cm\"), physical constants (c, G, N_A), derivatives and integrals (\"diff(x^3, x)\", \"integrate(x^2, 0, 3)\"), "
         "factoring (\"factor x^2 - 1\") and dates (\"today + 90 days\"). Returns each line's answer.",
         schema({{"expressions", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"minItems", 1}, {"maxItems", kLinesMost},
                                             {"description", "The lines, in order, e.g. [\"1284.40 * 17.5%\", \"1284.40 + 224.77\"]"}}},
                 {"degrees", degrees}},
                {QStringLiteral("expressions")})},
        {"solve", "Solve an equation",
         "Solve an equation for its unknown, with the steps a person would take where there are some: \"x^2 - 5x + 6 = 0\", "
         "\"2x + 3 = 11\", \"sin(x) = 0.5\", \"e^x = 10\". Gives the steps, the exact answer and a decimal one.",
         schema({{"equation", QJsonObject{{"type", "string"}, {"description", "The equation, e.g. \"x^2 - 5x + 6 = 0\" (\"= 0\" when left out)"}}},
                 {"degrees", degrees}},
                {QStringLiteral("equation")})},
        {"convert", "Convert units",
         "Convert between units or currencies: \"3 ft to cm\", \"72 °F to °C\", \"1.5 GiB to MB\", \"100 km/h to m/s\", "
         "\"100 USD to EUR\". Currencies use the exchange rates already saved on this computer (the answer says from when); "
         "it never goes online for new ones.",
         schema({{"text", QJsonObject{{"type", "string"}, {"description", "What to convert, e.g. \"3 ft to cm\""}}}}, {QStringLiteral("text")})},
        {"run_program", "Run a program",
         "Run a program in the Calculator's own small language for numbers, lists and tables of numbers, with if/for/while, "
         "functions and plots. Returns what it printed, its variables, an error with its line number, and each plot as a picture. "
         "Use it for loops, tables of values, statistics over a list, matrices, and drawing from data. The language: "
         "v = [1 2 3] is a list, A = [1 2; 3 4] a table (rows split by ;); 1:10 and 0:0.5:3 are ranges; + - * / ^ on tables are "
         "matrix sums, .* ./ .^ work number by number; v(2), v(end), A(2,:) pick parts (counting from 1); a line ending in ; "
         "prints nothing, any other prints its result; % starts a comment; for k = 1:5 ... end; if x > 2 ... elseif ... else ... "
         "end; while ... end; function y = f(x) ... end; disp(x), printf(\"%d items\\n\", n); sum mean median std max min sort "
         "cumsum sqrt abs round mod sin cos exp log linspace zeros ones rand size numel find; plot(x, y), plot(x, y, \"red\"), "
         "plot(x, y, \"--o\"), bar(y), scatter(x, y), title(\"…\"), xlabel, ylabel, legend, hold on. It runs for 10 seconds at most.",
         schema({{"program", QJsonObject{{"type", "string"}, {"description", "The program's text"}}}}, {QStringLiteral("program")})},
        {"plot", "Plot functions",
         "Draw functions of x as a picture: \"sin(x)\", \"x^2 - 2\", \"f(x) = e^(-x/5) * cos(x)\". Up to 6 functions, from xMin "
         "to xMax (default -10 to 10).",
         schema({{"functions", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}, {"minItems", 1}, {"maxItems", kFunctionsMost},
                                           {"description", "Functions of x"}}},
                 {"xMin", QJsonObject{{"type", "number"}, {"description", "Where x starts (default -10)"}}},
                 {"xMax", QJsonObject{{"type", "number"}, {"description", "Where x ends (default 10)"}}},
                 {"degrees", degrees}},
                {QStringLiteral("functions")})},
    };
    const bool annotations = version >= QLatin1String("2025-03-26");
    const bool titles = version >= QLatin1String("2025-06-18");
    QJsonArray out;
    for (const Tool &t : tools) {
        QJsonObject o{{"name", t.name}, {"description", t.description}, {"inputSchema", t.input}};
        if (titles) o.insert(QStringLiteral("title"), t.title);
        if (annotations)
            o.insert(QStringLiteral("annotations"), QJsonObject{{"title", t.title}, {"readOnlyHint", true}, {"destructiveHint", false},
                                                                {"idempotentHint", true}, {"openWorldHint", false}});
        out.append(o);
    }
    return out;
}

// ---- the tools themselves (on their own thread: libqalculate isn't thread-safe) ------------

QJsonObject textResult(const QString &text, bool error = false)
{
    return QJsonObject{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}, {"isError", error}};
}

class Tools : public QObject
{
  public:
    std::atomic<bool> stop{false};
    std::atomic<bool> loaded{false};
    std::atomic<bool> busy{false};

    void start()
    {
        m_calc = std::make_unique<CalcWorker>();
        if (!m_calc->load()) {
            m_loadError = QStringLiteral("libqalculate's definitions didn't load");
            return;
        }
        // What reaches outside a calculation: running commands, gnuplot, writing
        // the person's definitions, reading and writing files. Not for AI apps.
        for (MathFunction *f : {CALCULATOR->getFunctionById(FUNCTION_ID_COMMAND), CALCULATOR->getFunctionById(FUNCTION_ID_PLOT),
                                CALCULATOR->getFunctionById(FUNCTION_ID_SAVE), CALCULATOR->f_load, CALCULATOR->f_export})
            if (f) f->setActive(false);
        loaded = true;
    }

    QJsonObject call(const QString &tool, const QJsonObject &args, bool structured)
    {
        if (!m_calc) start();
        if (!loaded && tool != QLatin1String("run_program")) return textResult(m_loadError, true);
        QJsonObject r;
        if (tool == QLatin1String("calculate")) r = calculate(args);
        else if (tool == QLatin1String("solve")) r = solve(args);
        else if (tool == QLatin1String("convert")) r = convert(args);
        else if (tool == QLatin1String("run_program")) r = runProgram(args);
        else if (tool == QLatin1String("plot")) r = plot(args);
        if (!structured) r.remove(QStringLiteral("structuredContent"));
        return r;
    }

  private:
    static bool degreesOf(const QJsonObject &args) { return args.value(QLatin1String("degrees")).toBool(false); }

    QJsonObject calculate(const QJsonObject &args)
    {
        QStringList lines;
        const QJsonValue v = args.value(QLatin1String("expressions"));
        if (v.isString()) lines = v.toString().split(u'\n');
        else
            for (const QJsonValue &e : v.toArray()) {
                if (!e.isString()) return textResult(QStringLiteral("Each line must be text."), true);
                lines << e.toString();
            }
        if (lines.isEmpty()) return textResult(QStringLiteral("Give at least one line in \"expressions\"."), true);
        if (lines.size() > kLinesMost) return textResult(QStringLiteral("At most %1 lines at once.").arg(kLinesMost), true);
        for (QString &l : lines) {
            if (l.size() > kLineChars) return textResult(QStringLiteral("A line may have at most %1 characters.").arg(kLineChars), true);
            l.replace(u'\r', u' ');
        }
        const CalcWorker::Sheet sheet = m_calc->sheet(lines, degreesOf(args));
        QStringList text;
        QJsonArray out;
        int failed = 0;
        for (const QVariant &lv : sheet.lines) {
            const QVariantMap m = lv.toMap();
            const QString kind = m.value(QStringLiteral("kind")).toString();
            if (kind == QLatin1String("empty") || kind == QLatin1String("comment")) continue;
            const QString input = m.value(QStringLiteral("input")).toString(), note = m.value(QStringLiteral("note")).toString();
            QJsonObject one{{"input", input}};
            if (kind == QLatin1String("error")) {
                ++failed;
                one.insert(QStringLiteral("error"), m.value(QStringLiteral("error")).toString());
                text << input + QStringLiteral("  →  error: ") + m.value(QStringLiteral("error")).toString();
            } else {
                const QString answer = m.value(QStringLiteral("result")).toString();
                one.insert(QStringLiteral("answer"), answer);
                text << input + QStringLiteral("  →  ") + answer + (note.isEmpty() ? QString() : QStringLiteral("    (") + note + u')');
            }
            if (!note.isEmpty()) one.insert(QStringLiteral("note"), note);
            out.append(one);
        }
        QJsonObject r = textResult(text.join(u'\n'), failed > 0 && failed == out.size());
        r.insert(QStringLiteral("structuredContent"), QJsonObject{{"lines", out}});
        return r;
    }

    QJsonObject solve(const QJsonObject &args)
    {
        const QString eq = str(args, "equation").trimmed();
        if (eq.isEmpty()) return textResult(QStringLiteral("Give the equation in \"equation\"."), true);
        if (eq.size() > kLineChars) return textResult(QStringLiteral("The equation may have at most %1 characters.").arg(kLineChars), true);
        const QVariantMap s = m_calc->solve(eq, degreesOf(args));
        QStringList text;
        QJsonObject sc;
        if (s.contains(QStringLiteral("equation"))) {
            text << s.value(QStringLiteral("equation")).toString();
            sc.insert(QStringLiteral("equation"), s.value(QStringLiteral("equation")).toString());
        }
        QJsonArray steps;
        for (const QVariant &v : s.value(QStringLiteral("steps")).toList()) {
            const QVariantMap st = v.toMap();
            text << QStringLiteral("  %1. %2    (%3)").arg(st.value(QStringLiteral("n")).toString(), st.value(QStringLiteral("math")).toString(),
                                                        st.value(QStringLiteral("why")).toString());
            steps.append(QJsonObject{{"math", st.value(QStringLiteral("math")).toString()}, {"why", st.value(QStringLiteral("why")).toString()}});
        }
        if (!steps.isEmpty()) sc.insert(QStringLiteral("steps"), steps);
        if (s.contains(QStringLiteral("error"))) {
            text << QStringLiteral("error: ") + s.value(QStringLiteral("error")).toString();
            sc.insert(QStringLiteral("error"), s.value(QStringLiteral("error")).toString());
            QJsonObject r = textResult(text.join(u'\n'), true);
            r.insert(QStringLiteral("structuredContent"), sc);
            return r;
        }
        for (const char *key : {"answer", "approx", "note"}) {
            const QString v = s.value(QLatin1String(key)).toString();
            if (v.isEmpty()) continue;
            text << v;
            sc.insert(QLatin1String(key), v);
        }
        QJsonObject r = textResult(text.join(u'\n'));
        r.insert(QStringLiteral("structuredContent"), sc);
        return r;
    }

    QJsonObject convert(const QJsonObject &args)
    {
        const QString what = str(args, "text").trimmed();
        if (what.isEmpty()) return textResult(QStringLiteral("Give what to convert in \"text\", e.g. \"3 ft to cm\"."), true);
        if (what.size() > kLineChars) return textResult(QStringLiteral("At most %1 characters.").arg(kLineChars), true);
        const QVariantMap c = m_calc->convert(what);
        QJsonObject sc{{"input", what}};
        if (c.contains(QStringLiteral("error"))) {
            sc.insert(QStringLiteral("error"), c.value(QStringLiteral("error")).toString());
            QJsonObject r = textResult(what + QStringLiteral("  →  error: ") + c.value(QStringLiteral("error")).toString(), true);
            r.insert(QStringLiteral("structuredContent"), sc);
            return r;
        }
        const QString result = c.value(QStringLiteral("result")).toString();
        QString note = c.value(QStringLiteral("note")).toString();
        sc.insert(QStringLiteral("answer"), result);
        // Currency: from when the saved rates are
        if (CALCULATOR->exchangeRatesUsed()) {
            const QString when = m_calc->ratesInfo().value(QStringLiteral("date")).toString();
            if (!when.isEmpty()) {
                note = QStringLiteral("with the exchange rates saved on this computer, of %1").arg(when);
                sc.insert(QStringLiteral("ratesDate"), when);
            }
        }
        if (!note.isEmpty()) sc.insert(QStringLiteral("note"), note);
        QJsonObject r = textResult(what + QStringLiteral("  →  ") + result + (note.isEmpty() ? QString() : QStringLiteral("    (") + note + u')'));
        r.insert(QStringLiteral("structuredContent"), sc);
        return r;
    }

    QJsonObject runProgram(const QJsonObject &args)
    {
        const QString program = str(args, "program");
        if (program.trimmed().isEmpty()) return textResult(QStringLiteral("Give the program's text in \"program\"."), true);
        if (program.size() > kProgramChars) return textResult(QStringLiteral("A program may have at most %1 characters.").arg(kProgramChars), true);
        const calclang::Result res = m_lang.run(program, &stop, kCallMs);
        QJsonArray content;
        QString printed;
        int shown = 0;
        for (const QString &l : res.output) {
            if (printed.size() + l.size() > kOutputChars) {
                printed += QStringLiteral("… and %1 more lines\n").arg(res.output.size() - shown);
                break;
            }
            printed += l + u'\n';
            ++shown;
        }
        QStringList text;
        if (!printed.isEmpty()) text << printed.chopped(1);
        QJsonArray vars;
        QStringList varText;
        for (const calclang::Variable &v : res.variables) {
            const QString size = QStringLiteral("%1×%2").arg(v.rows).arg(v.cols);
            vars.append(QJsonObject{{"name", v.name}, {"kind", v.kind}, {"size", size}, {"preview", v.preview}});
            varText << QStringLiteral("%1 = %2 (%3%4)").arg(v.name, v.preview, v.kind, v.kind == QLatin1String("matrix") ? u' ' + size : QString());
        }
        if (!varText.isEmpty()) text << QStringLiteral("Variables: ") + varText.join(QStringLiteral("; "));
        if (!res.ok) text << (res.errorLine > 0 ? QStringLiteral("Error on line %1: %2").arg(res.errorLine).arg(res.error) : QStringLiteral("Error: ") + res.error);
        if (text.isEmpty()) text << QStringLiteral("(It ran, and printed nothing.)");
        const qsizetype first = std::max<qsizetype>(0, res.figures.size() - kFiguresMost);
        if (!res.figures.isEmpty())
            text << (res.figures.size() > kFiguresMost ? QStringLiteral("Its last %1 of %2 plots:").arg(kFiguresMost).arg(res.figures.size())
                                                       : QStringLiteral("Its plots:"));
        content.append(QJsonObject{{"type", "text"}, {"text", text.join(u'\n')}});
        for (qsizetype i = first; i < res.figures.size(); ++i)
            content.append(QJsonObject{{"type", "image"}, {"mimeType", "image/png"}, {"data", QString::fromLatin1(drawFigure(res.figures[i]).toBase64())}});
        QJsonObject sc{{"output", QJsonArray::fromStringList(res.output.mid(0, shown))}, {"variables", vars}, {"figures", int(res.figures.size())},
                       {"ok", res.ok}, {"stopped", res.stopped}};
        if (!res.ok) {
            sc.insert(QStringLiteral("error"), res.error);
            if (res.errorLine > 0) sc.insert(QStringLiteral("errorLine"), res.errorLine);
        }
        return QJsonObject{{"content", content}, {"isError", !res.ok}, {"structuredContent", sc}};
    }

    QJsonObject plot(const QJsonObject &args)
    {
        QStringList given;
        const QJsonValue fv = args.value(QLatin1String("functions"));
        if (fv.isString()) given << fv.toString();
        else
            for (const QJsonValue &e : fv.toArray()) given << e.toString();
        given.removeAll(QString());
        if (given.isEmpty()) return textResult(QStringLiteral("Give at least one function of x in \"functions\"."), true);
        if (given.size() > kFunctionsMost) return textResult(QStringLiteral("At most %1 functions at once.").arg(kFunctionsMost), true);
        const double x0 = args.value(QLatin1String("xMin")).toDouble(-10), x1 = args.value(QLatin1String("xMax")).toDouble(10);
        if (!std::isfinite(x0) || !std::isfinite(x1) || !(x0 < x1) || std::fabs(x0) > 1e12 || std::fabs(x1) > 1e12 || x1 - x0 < 1e-9)
            return textResult(QStringLiteral("xMin must be below xMax (finite numbers)."), true);
        // Each as a worksheet function of its own, compiled for drawing
        static const QRegularExpression named(QStringLiteral(R"(^\s*([A-Za-z][A-Za-z0-9_]*)\s*\(\s*x\s*\)\s*:?=\s*(.+)$)"));
        static const QRegularExpression yIs(QStringLiteral(R"(^\s*y\s*=\s*(.+)$)"));
        QStringList lines, names, labels;
        for (int i = 0; i < given.size(); ++i) {
            QString f = given[i].trimmed();
            if (f.size() > kLineChars) return textResult(QStringLiteral("A function may have at most %1 characters.").arg(kLineChars), true);
            f.replace(u'\n', u' ');
            if (const auto m = named.match(f); m.hasMatch()) {
                lines << f;
                names << m.captured(1);
                labels << f;
                continue;
            }
            if (const auto m = yIs.match(f); m.hasMatch()) f = m.captured(1);
            const QString name = QStringLiteral("zplot%1").arg(i + 1);
            lines << name + QStringLiteral("(x) = ") + f;
            names << name;
            labels << QStringLiteral("y = ") + f;
        }
        const CalcWorker::Sheet sheet = m_calc->sheet(lines, degreesOf(args));
        static const char *const palette[] = {"#1D4ED8", "#B3261E", "#1B6E20", "#C2410C", "#6D28D9", "#0E7490"};
        calclang::Figure fig;
        QStringList left;
        QVector<double> all;
        constexpr int samples = 801;
        for (int i = 0; i < names.size(); ++i) {
            const ProgramPtr prog = sheet.programs.value(names[i]);
            if (!prog) {
                QString why;
                for (const QVariant &v : sheet.lines) {
                    const QVariantMap m = v.toMap();
                    if (m.value(QStringLiteral("name")).toString() == names[i] || m.value(QStringLiteral("input")).toString() == lines[i])
                        why = m.value(QStringLiteral("note")).toString().isEmpty() ? m.value(QStringLiteral("error")).toString()
                                                                                    : m.value(QStringLiteral("note")).toString();
                }
                left << labels[i] + (why.isEmpty() ? QString() : QStringLiteral(" (") + why + u')');
                continue;
            }
            calclang::Series s;
            s.colour = QString::fromLatin1(palette[fig.series.size() % 6]);
            s.label = labels[i];
            for (int k = 0; k < samples; ++k) {
                if (stop) break;
                const double x = x0 + (x1 - x0) * k / (samples - 1);
                const double y = (*prog)(x);
                s.x << x;
                s.y << y;
                if (std::isfinite(y)) all << y;
            }
            fig.series << s;
        }
        if (fig.series.isEmpty())
            return textResult(QStringLiteral("None of them could be drawn: ") + left.join(QStringLiteral("; ")), true);
        fig.legend = fig.series.size() > 1;
        if (fig.series.size() == 1) fig.title = fig.series.first().label;
        // The y range: all of it, unless an asymptote shoots off (then the middle 96 %)
        double lo = 0, hi = 0;
        if (!all.isEmpty()) {
            std::sort(all.begin(), all.end());
            lo = all.first();
            hi = all.last();
            const double p2 = all[qsizetype(all.size() * 0.02)], p98 = all[qsizetype((all.size() - 1) * 0.98)];
            if (hi - lo > 20 * std::max(p98 - p2, 1e-12)) {
                const double pad = std::max(p98 - p2, 1e-9) * 0.15;
                lo = p2 - pad;
                hi = p98 + pad;
            } else {
                const double pad = std::max(hi - lo, 1e-9) * 0.06;
                lo -= pad;
                hi += pad;
            }
        }
        QStringList drawn;
        for (const calclang::Series &s : std::as_const(fig.series)) drawn << s.label;
        QStringList text{QStringLiteral("Drew %1 from x = %2 to %3 (y from %4 to %5).")
                             .arg(drawn.join(QStringLiteral(", ")))
                             .arg(x0)
                             .arg(x1)
                             .arg(lo, 0, 'g', 4)
                             .arg(hi, 0, 'g', 4)};
        if (!left.isEmpty()) text << QStringLiteral("Not drawn: ") + left.join(QStringLiteral("; "));
        const QByteArray png = drawFigure(fig, lo, hi);
        return QJsonObject{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text.join(u'\n')}},
                                                  QJsonObject{{"type", "image"}, {"mimeType", "image/png"}, {"data", QString::fromLatin1(png.toBase64())}}}},
                           {"isError", false},
                           {"structuredContent", QJsonObject{{"drawn", int(fig.series.size())}, {"notDrawn", QJsonArray::fromStringList(left)},
                                                             {"yMin", lo}, {"yMax", hi}}}};
    }

    std::unique_ptr<CalcWorker> m_calc;
    QString m_loadError;
    calclang::Interpreter m_lang;
};

// ---- the protocol (on the main thread) ------------------------------------------------------

class Server : public QObject
{
  public:
    Server(Tools *tools, QObject *parent = nullptr) : QObject(parent), m_tools(tools), m_in(0, QSocketNotifier::Read)
    {
        connect(&m_in, &QSocketNotifier::activated, this, [this] { read(); });
        m_watch.setInterval(100);
        connect(&m_watch, &QTimer::timeout, this, [this] { watch(); });
    }
    ~Server() override { stopStopper(); }

  private:
    struct Call
    {
        QJsonValue id;
        QString tool;
        QJsonObject args;
    };

    void read()
    {
        char buf[65536];
        const ssize_t n = ::read(0, buf, sizeof buf);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
        if (n <= 0) {
            // The client went: what it asked for is finished, then the server ends
            m_in.setEnabled(false);
            m_ended = true;
            if (!m_running && m_queue.empty()) QCoreApplication::quit();
            return;
        }
        m_buf.append(buf, n);
        for (qsizetype nl; (nl = m_buf.indexOf('\n')) >= 0;) {
            const QByteArray line = m_buf.left(nl);
            m_buf.remove(0, nl + 1);
            if (m_skipping) {
                m_skipping = false;
                continue;
            }
            handle(line.trimmed());
        }
        if (m_buf.size() > kLineMost) {
            // A message too long to be one of ours: dropped up to its end
            m_buf.clear();
            m_skipping = true;
            error(QJsonValue::Null, -32600, QStringLiteral("That message is too long."));
        }
    }

    void handle(const QByteArray &line)
    {
        if (line.isEmpty()) return;
        QJsonParseError pe{};
        const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
        if (pe.error != QJsonParseError::NoError) return error(QJsonValue::Null, -32700, QStringLiteral("That isn't JSON."));
        if (doc.isArray()) return error(QJsonValue::Null, -32600, QStringLiteral("Batches aren't supported: one message a line."));
        const QJsonObject m = doc.object();
        const QString method = m.value(QLatin1String("method")).toString();
        const bool request = m.contains(QLatin1String("id"));
        const QJsonValue id = m.value(QLatin1String("id"));
        const QJsonObject params = m.value(QLatin1String("params")).toObject();
        if (method.isEmpty()) {
            // An answer to a request of ours (there are none), or nothing
            if (request && !m.contains(QLatin1String("result")) && !m.contains(QLatin1String("error")))
                error(id, -32600, QStringLiteral("A request needs a method."));
            return;
        }
        if (!request) {
            if (method == QLatin1String("notifications/cancelled")) cancel(params.value(QLatin1String("requestId")));
            return;   // notifications/initialized and the rest: nothing to do
        }
        if (!(id.isString() || id.isDouble())) return error(QJsonValue::Null, -32600, QStringLiteral("A request's id must be a string or a number."));
        if (method == QLatin1String("initialize")) {
            const QString asked = params.value(QLatin1String("protocolVersion")).toString();
            m_version = kVersions.contains(asked) ? asked : kVersions.first();
            return reply(id, QJsonObject{
                                 {"protocolVersion", m_version},
                                 {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", false}}}}},
                                 {"serverInfo", QJsonObject{{"name", "zirah-calculator"}, {"title", "Zirah Calculator"}, {"version", "0.9.8"}}},
                                 {"instructions",
                                  "Zirah's Calculator: exact sums, percentages, units, equations, plots and small programs. Use it for any "
                                  "arithmetic instead of working numbers out yourself, and give the person its answers. It never goes "
                                  "online and can't open files."},
                             });
        }
        if (method == QLatin1String("ping")) return reply(id, QJsonObject{});
        if (method == QLatin1String("tools/list")) return reply(id, QJsonObject{{"tools", toolList(m_version)}});
        if (method == QLatin1String("tools/call")) {
            const QString name = params.value(QLatin1String("name")).toString();
            static const QStringList known{QStringLiteral("calculate"), QStringLiteral("solve"), QStringLiteral("convert"), QStringLiteral("run_program"),
                                           QStringLiteral("plot")};
            if (!known.contains(name)) return error(id, -32602, QStringLiteral("There's no tool called \"%1\".").arg(name.left(80)));
            const QJsonValue a = params.value(QLatin1String("arguments"));
            if (!a.isUndefined() && !a.isNull() && !a.isObject()) return error(id, -32602, QStringLiteral("The arguments must be an object."));
            if (int(m_queue.size()) >= kQueueMost) return error(id, -32000, QStringLiteral("Too many calls at once; wait for the answers."));
            m_queue.push_back({id, name, a.toObject()});
            next();
            return;
        }
        error(id, -32601, QStringLiteral("There's no method \"%1\" here.").arg(method.left(80)));
    }

    void next()
    {
        if (m_running || m_queue.empty()) {
            if (!m_running && m_queue.empty() && m_ended) QCoreApplication::quit();
            return;
        }
        m_current = m_queue.front();
        m_queue.pop_front();
        m_running = true;
        m_stopAsked = m_cancelled = false;
        m_tools->stop = false;
        m_tools->busy = true;
        m_clock.start();
        m_watch.start();
        // And should this thread be held up too (a computer far too busy), the
        // kernel ends it a little later all the same
        ::alarm(unsigned((kCallMs + kStuckMs) / 1000 + 5));
        const quint64 seq = ++m_seq;
        const Call c = m_current;
        const bool structured = m_version >= QLatin1String("2025-06-18");
        Tools *tools = m_tools;
        QMetaObject::invokeMethod(
            tools,
            [this, tools, c, seq, structured] {
                const QJsonObject r = tools->call(c.tool, c.args, structured);
                tools->busy = false;
                QMetaObject::invokeMethod(this, [this, seq, r] { finished(seq, r); }, Qt::QueuedConnection);
            },
            Qt::QueuedConnection);
    }

    void finished(quint64 seq, QJsonObject r)
    {
        if (seq != m_seq || !m_running) return;
        m_running = false;
        m_watch.stop();
        ::alarm(0);
        stopStopper();
        if (!m_cancelled) {
            if (m_stopAsked && r.value(QLatin1String("isError")).toBool() == false) {
                // Stopped at its time: what it got so far, said plainly
                QJsonArray content = r.value(QLatin1String("content")).toArray();
                content.prepend(QJsonObject{{"type", "text"}, {"text", QStringLiteral("Stopped: it ran longer than %1 seconds, so what follows may be cut short.").arg(kCallMs / 1000)}});
                r.insert(QStringLiteral("content"), content);
                r.insert(QStringLiteral("isError"), true);
            }
            reply(m_current.id, r);
        }
        next();
    }

    void cancel(const QJsonValue &requestId)
    {
        for (auto it = m_queue.begin(); it != m_queue.end(); ++it)
            if (it->id == requestId) {
                m_queue.erase(it);
                return;
            }
        if (m_running && m_current.id == requestId) {
            m_cancelled = true;
            askToStop();
        }
    }

    // Past its time: asked to stop (the language looks at the flag, libqalculate is
    // aborted again and again until the call is over); long past it, the server ends
    void watch()
    {
        if (!m_running) return;
        const qint64 ms = m_clock.elapsed();
        if (ms >= kCallMs && !m_stopAsked) askToStop();
        if (ms >= kCallMs + kStuckMs) {
            if (!m_cancelled) reply(m_current.id, textResult(QStringLiteral("Stopped: it ran longer than %1 seconds.").arg(kCallMs / 1000), true));
            std::fflush(stdout);
            std::fprintf(stderr, "zirah-calculator: a %s call didn't stop when asked; ending\n", qPrintable(m_current.tool));
            ::_exit(3);
        }
    }

    void askToStop()
    {
        m_stopAsked = true;
        m_tools->stop = true;
        if (m_stopper.joinable()) return;
        m_stopperRun = true;
        Tools *tools = m_tools;
        // (abort() waits for the calculation to wind down: never on this thread)
        m_stopper = std::thread([this, tools] {
            while (m_stopperRun && tools->busy) {
                if (tools->loaded && CALCULATOR) CALCULATOR->abort();
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        });
    }

    void stopStopper()
    {
        m_stopperRun = false;
        if (m_stopper.joinable()) m_stopper.join();
    }

    void reply(const QJsonValue &id, const QJsonObject &result) { send(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}}); }
    void error(const QJsonValue &id, int code, const QString &message)
    {
        send(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", code}, {"message", message}}}});
    }
    void send(const QJsonObject &o)
    {
        const QByteArray line = QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
        for (qsizetype at = 0; at < line.size();) {
            const ssize_t w = ::write(1, line.constData() + at, size_t(line.size() - at));
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) ::_exit(0);   // nobody to answer any more
            at += w;
        }
    }

    Tools *m_tools;
    QSocketNotifier m_in;
    QTimer m_watch;
    QElapsedTimer m_clock;
    QByteArray m_buf;
    bool m_skipping = false, m_ended = false, m_running = false, m_stopAsked = false, m_cancelled = false;
    std::deque<Call> m_queue;
    Call m_current;
    quint64 m_seq = 0;
    QString m_version = kVersions.first();
    std::thread m_stopper;
    std::atomic<bool> m_stopperRun{false};
};

} // namespace

int serve(int argc, char *argv[])
{
    // Started by systemd for one connection (Ask Professor's, Accept=yes):
    // that connection is file descriptor 3, and it answers there
    if (qEnvironmentVariableIntValue("LISTEN_FDS") == 1 && qgetenv("LISTEN_PID").toLongLong() == ::getpid()) {
        ::dup2(3, 0);
        ::dup2(3, 1);
        for (const char *v : {"LISTEN_FDS", "LISTEN_PID", "LISTEN_FDNAMES"}) qunsetenv(v);
    }
    // Nothing else it was handed stays open
    ::close_range(3, ~0U, 0);
    ::signal(SIGPIPE, SIG_IGN);
    // No window, no screen, no bus: pictures are drawn off screen
    qputenv("QT_QPA_PLATFORM", "offscreen");
    for (const char *v : {"WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "QT_QPA_PLATFORMTHEME", "QT_PLUGIN_PATH", "QML2_IMPORT_PATH"})
        qunsetenv(v);
    // Answers for AI tools look the same on every computer: "." for decimals, English words
    qputenv("LC_ALL", "C.UTF-8");
    qunsetenv("LANGUAGE");
    QString why;
    if (!wallIn(&why)) {
        std::fprintf(stderr, "zirah-calculator: %s, so it doesn't answer AI tools\n", qPrintable(why));
        return 70;
    }
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-calculator"));
    QThread thread;
    thread.setObjectName(QStringLiteral("calculator"));
    auto *tools = new Tools;
    tools->moveToThread(&thread);
    thread.start();
    // libqalculate loads while the client says hello
    QMetaObject::invokeMethod(tools, [tools] { tools->start(); }, Qt::QueuedConnection);
    int rc = 0;
    {
        Server server(tools);
        rc = app.exec();
    }
    // A call still running when stdin ended can't be waited for
    if (tools->busy) {
        std::fflush(stdout);
        ::_exit(rc);
    }
    QMetaObject::invokeMethod(tools, [tools] { delete tools; }, Qt::BlockingQueuedConnection);
    thread.quit();
    thread.wait();
    return rc;
}

} // namespace calcmcp
