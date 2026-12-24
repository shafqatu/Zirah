---
name: zirah-calculator
description: Work out sums, percentages, unit and currency conversions, equations, plots and small number programs exactly with Zirah's Calculator instead of doing the arithmetic yourself. Use it whenever an answer depends on a number you would otherwise work out in your head, however simple it looks.
---

# Zirah's Calculator

Zirah's Calculator works numbers out exactly. Use it
for every number in your answer that has to be worked out: totals, tips,
discounts, interest, averages, unit conversions, dates and times, equations,
tables of values. Don't guess or work it out in your head, even for a sum that
looks easy; ask the Calculator and give its answer.

It never goes online and can't open, read or write files. Each call is stopped
after 10 seconds.

## As MCP tools (server `zirah-calculator`)

- `calculate` with `expressions`: a list of lines, worked out top to bottom
  like a worksheet. A line such as `price = 1284.40` or `f(x) = x^2 + 1` can be
  used by the lines below it. Each line gets its answer.
- `solve` with `equation`: solves for the unknown, with the steps.
- `convert` with `text`: units and currencies, e.g. `3 ft to cm`. Currencies
  use the exchange rates already saved on the computer; the answer says from
  when. It never fetches new rates, so say so if the date matters.
- `run_program` with `program`: runs a program in the Calculator's own small
  language (below). Returns what it printed, its variables, an error with its
  line number, and each plot as a picture.
- `plot` with `functions` (up to 6 functions of x), `xMin`, `xMax`: a picture.

`calculate`, `solve` and `plot` take `degrees: true` for angles in degrees
(radians otherwise).

## On the command line

When the tools aren't there, the same Calculator answers in a terminal:

```
zirah-calculator --eval "1284.40 * 17.5%" "1284.40 + ans"
zirah-calculator --eval "price = 1284.40" "price * 0.85"
zirah-calculator --solve "x^2 - 5x + 6 = 0"
zirah-calculator --degrees --eval "sin(30)"
```

`--eval` prints each line with its answer (`input  →  answer`); `--solve`
prints the steps, then the answer. Quote every line.

## What a line can hold

- Arithmetic: `1/3 + 1/6`, `2^200`, `100!` (very long answers come back
  rounded, marked `≈`)
- Percentages: `240 + 15%`, `17.5% of 1284.40`, `(52 - 40) / 40 to %`
- Units: `5 ft 11 in to cm`, `3 m + 40 cm`, `60 mph to km/h`, `2 cups to ml`,
  `1.5 GiB to MB`, `72 °F to °C`
- Constants: `c`, `G`, `N_A`, `pi`, `e`
- Functions: `sqrt(2)`, `ln(10)`, `log(1000, 10)`, `sin(pi/6)`, `round(2.567, 2)`
- Calculus and algebra: `diff(x^3, x)`, `integrate(x^2, 0, 3)`, `factor x^2 - 1`
- Dates: `today + 90 days`, `days(2026-01-01, 2026-12-25)`
- Your own names: `rate = 4.5%`, `f(x) = x^2 + 1`, then `f(3) * rate`

## Programs: the Calculator's own small language

For anything with loops, lists or tables of numbers, use `run_program`.
Programs are plain text; saved ones end in `.calc`.

- A list: `v = [3 4 12]`; a table, rows split by `;`: `A = [1 2; 3 4]`
- Ranges: `1:10`, `0:0.5:3` (start, step, end)
- `+ - * / ^` on tables follow the rules of matrices; `.* ./ .^` work number by
  number: `v .^ 2` squares each number of v
- Picking parts, counting from 1: `v(2)`, `v(end)`, `v(2:end)`, `A(2, :)` (a
  row), `A(:, 1)` (a column), `v(v > 3)` (those above 3)
- A line ending in `;` prints nothing; any other line prints its result
- `%` or `#` starts a comment
- `if x > 2 … elseif … else … end`, `for k = 1:5 … end`, `while … end`,
  `break`, `continue`
- Functions, anywhere in the program:
  `function y = square(x) … end`, `function [lo, hi] = ends(v) … end`
- Printing: `disp(x)`, `printf("%d items cost %.2f\n", n, total)`
- Built in: `sum prod cumsum mean median std var max min sort find any all
  abs sqrt exp log log10 sin cos tan round floor ceil mod numel size length
  zeros ones eye rand linspace reshape inv det isprime primes factorial`
- Plots: `plot(x, y)`, `plot(x, y, "red")`, `plot(x, y, "--o")` (dashed with
  rings), `scatter(x, y)`, `bar(y)`, `title("…")`, `xlabel("…")`,
  `ylabel("…")`, `legend("first", "second")`, `hold on` to add to the last
  plot. Colours: red, green, blue, orange, purple, cyan, magenta, yellow.

A worked example:

```
balance = 12000; rate = 0.049 / 12; pay = 350;
months = 0;
while balance > 0
  balance = balance * (1 + rate) - pay;
  months = months + 1;
end
printf("Paid off after %d months\n", months)
```

## Limits

- 10 seconds a call; a longer one is stopped and says so.
- No files, no internet. Currency rates are only the saved ones.
- Programs: at most 10 million numbers in one table and 50 million in all,
  5000 printed lines, 20 plots. Only real numbers (no complex numbers in
  programs: `sqrt(-1)` gives NaN; `calculate` does know `i`).
- Give the person the Calculator's answer as it came back, rounded only as they
  asked.
