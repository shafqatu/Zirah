// The example programs in the Program tab's [Examples ▾] menu.
#include "internal.h"

namespace calclang {

// A translated text as a comment (one line) or inside "…" in a program.
static QString comment(const QString &t)
{
    return QString(t).replace(QLatin1Char('\n'), QLatin1Char(' '));
}
static QString quoted(const QString &t)
{
    QString s = comment(t);
    s.remove(QLatin1Char('\\'));
    s.replace(QLatin1Char('"'), QLatin1Char('\''));
    return QLatin1Char('"') + s + QLatin1Char('"');
}

QVector<QPair<QString, QString>> examples()
{
    QVector<QPair<QString, QString>> out;

    const QString waves = QCoreApplication::translate("Program", "Squares and a fading wave");
    out.append({waves, QStringLiteral("% ") + comment(QCoreApplication::translate("Program", "Squares, their sum, and a fading wave"))
                           + QStringLiteral("\n"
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
                                            "  disp(")
                           + quoted(QCoreApplication::translate("Program", "a big total"))
                           + QStringLiteral(")\n"
                                            "end\n")});

    const QString primes = QCoreApplication::translate("Program", "Primes below 100");
    out.append({primes, QStringLiteral("% ") + comment(primes)
                            + QStringLiteral("\n"
                                             "n = 100;\n"
                                             "keep = true(1, n);\n"
                                             "keep(1) = false;\n"
                                             "for k = 2:floor(sqrt(n))\n"
                                             "  if keep(k)\n"
                                             "    keep(k*k:k:n) = false;\n"
                                             "  end\n"
                                             "end\n"
                                             "p = find(keep)\n"
                                             "count = numel(p)\n"
                                             "same = isequal(p, primes(n))\n"
                                             "bar(p(2:end), diff(p))\n"
                                             "title(")
                            + quoted(QCoreApplication::translate("Program", "Gaps between primes"))
                            + QStringLiteral(")\n")});

    const QString loan = QCoreApplication::translate("Program", "Loan payments");
    out.append({loan, QStringLiteral("% ") + comment(loan)
                          + QStringLiteral("\n"
                                           "amount = 20000;\n"
                                           "yearlyPercent = 6;\n"
                                           "months = 60;\n"
                                           "rate = yearlyPercent / 100 / 12;\n"
                                           "payment = amount * rate / (1 - (1 + rate)^-months)\n"
                                           "owed = zeros(1, months);\n"
                                           "left = amount;\n"
                                           "for m = 1:months\n"
                                           "  left = left * (1 + rate) - payment;\n"
                                           "  owed(m) = left;\n"
                                           "end\n"
                                           "interest = payment * months - amount\n"
                                           "plot(1:months, owed, \"blue\")\n"
                                           "title(")
                          + quoted(QCoreApplication::translate("Program", "Still owed"))
                          + QStringLiteral(")\nxlabel(") + quoted(QCoreApplication::translate("Program", "month"))
                          + QStringLiteral(")\n")});

    const QString ball = QCoreApplication::translate("Program", "Falling ball");
    out.append({ball, QStringLiteral("% ") + comment(ball)
                          + QStringLiteral("\n"
                                           "g = 9.81;\n"
                                           "h = 20;  v = 0;  dt = 0.01;\n"
                                           "t = 0:dt:6;\n"
                                           "height = zeros(size(t));\n"
                                           "for k = 1:numel(t)\n"
                                           "  height(k) = h;\n"
                                           "  v = v - g*dt;\n"
                                           "  h = h + v*dt;\n"
                                           "  if h < 0\n"
                                           "    h = -h;\n"
                                           "    v = -0.8 * v;\n"
                                           "  end\n"
                                           "end\n"
                                           "landsAt = sqrt(2*20/g)\n"
                                           "plot(t, height, \"orange\")\n"
                                           "title(")
                          + quoted(ball) + QStringLiteral(")\nxlabel(")
                          + quoted(QCoreApplication::translate("Program", "time (s)")) + QStringLiteral(")\nylabel(")
                          + quoted(QCoreApplication::translate("Program", "height (m)")) + QStringLiteral(")\n")});

    const QString matrices = QCoreApplication::translate("Program", "Matrix basics");
    out.append({matrices, QStringLiteral("% ") + comment(matrices)
                              + QStringLiteral("\n"
                                               "A = [4 -2 1; 3 6 -4; 2 1 8]\n"
                                               "At = A'\n"
                                               "B = inv(A)\n"
                                               "check = A * B\n"
                                               "b = [12; -25; 32];\n"
                                               "x = A \\ b\n"
                                               "d = det(A)\n")});
    return out;
}

} // namespace calclang
