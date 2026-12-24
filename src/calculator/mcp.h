#pragma once
// zirah-calculator --mcp: the Calculator as a tool for AI apps (0.9.8, "AI
// tools can use the Calculator"). An MCP server on standard input and output:
// JSON-RPC 2.0, one message a line (protocol versions 2025-11-25, 2025-06-18,
// 2025-03-26 and 2024-11-05). Its tools:
//
//   calculate    worksheet lines, top to bottom (definitions carry down)
//   solve        an equation, with its steps
//   convert      units; currency only from the rates already saved here
//   run_program  a program in the Calculator's own small language (Programs:
//                numbers, lists and tables of numbers, if/for/while,
//                functions, plots): what it printed, its variables, its
//                plots as pictures
//   plot         functions of x as a picture
//
// The answers are the window's own (libqalculate through CalcWorker, the
// language through calclang). Each call is stopped after 10 seconds.
//
// Who sends the sums can't be trusted (a model, an app in a Linux box), so
// before anything is read the Calculator walls itself in (mcpwalls.cpp): it
// can't make a socket of any kind (no network, no buses), can't start a
// program or a process, reads only the system's files, its fonts and
// libqalculate's own definitions and saved rates, and writes nothing.
// libqalculate's functions that reach outside a calculation (command, plot,
// save, load, export) are switched off. The Calculator answers in English:
// what it says is for the AI app, which words it for the person.
#include <QByteArray>
#include <QString>

namespace calclang {
struct Figure;
}

namespace calcmcp {

/** zirah-calculator --mcp: serves until standard input ends (never without its walls). */
int serve(int argc, char *argv[]);

/** The walls (mcpwalls.cpp): false, with why, when one couldn't be put up (then nothing is served). */
bool wallIn(QString *why);

/** A figure as an 800 by 500 PNG picture (mcpdraw.cpp): its series, title, axis names and
 *  legend. The y range is the points' own unless yMin < yMax are given (functions that
 *  shoot off at an asymptote). */
QByteArray drawFigure(const calclang::Figure &figure, double yMin = 0, double yMax = 0);

} // namespace calcmcp
