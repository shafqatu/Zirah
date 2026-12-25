// fuzz-calculator-program: a Calculator program (.calc, plain UTF-8 text)
// someone sent, opened in the Program tab and run, or handed to
// zirah-calculator --mcp by an AI app. The text goes to the real language
// (src/calculator/lang): calclang::Interpreter::run, which parses it
// (parse.cpp) and runs it (eval.cpp, ops.cpp, builtins.cpp, figures.cpp,
// format.cpp), then one >> command in the kept workspace.
//
// Programs may loop for ever by design (while true … end), so each run has
// the interpreter's own time limit, the one --mcp gives every call (there
// 10 s; here 300 ms, so the fuzzer keeps going). The language's own limits
// on memory, output lines, figures and call depth stay as they are.
#include "lang.h"

#include <QCoreApplication>

#include <cstdio>

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    static QCoreApplication app(*argc, *argv);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    // CalcEngine::readProgramFile: the file as UTF-8
    const QString text = QString::fromUtf8(reinterpret_cast<const char *>(data), qsizetype(size));
    calclang::Interpreter interpreter;
    const calclang::Result r = interpreter.run(text, nullptr, 300);
    // ZIRAH_FUZZ_SHOW=1: what it said (to look at one kept input)
    static const bool show = qEnvironmentVariableIntValue("ZIRAH_FUZZ_SHOW") == 1;
    if (show)
        std::fprintf(stderr, "ok %d, line %d: %s\n%s\n", int(r.ok), r.errorLine, qPrintable(r.error),
                     qPrintable(r.output.mid(0, 20).join(QLatin1Char('\n'))));
    // The >> line afterwards: the program's last line again, in the kept workspace
    const QString last = text.section(QLatin1Char('\n'), -1, -1, QString::SectionSkipEmpty);
    if (!last.isEmpty() && last.size() < 400) (void)interpreter.command(last, nullptr, 300);
    return 0;
}
