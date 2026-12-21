// Zirah AI in Calc: a formula from words into the current cell, and a
// formula explained (board OfficeAICalc). It hands only the labels and
// numbers near the cell, never other sheets; a formula that comes out as an
// error isn't written.
#include "panel.hxx"
#include "textops.hxx"

#include <com/sun/star/container/XNamed.hpp>
#include <com/sun/star/sheet/XCellAddressable.hpp>
#include <com/sun/star/sheet/XCellRangeData.hpp>
#include <com/sun/star/sheet/XSheetAnnotationsSupplier.hpp>
#include <com/sun/star/sheet/XSheetAnnotations.hpp>
#include <com/sun/star/sheet/XSpreadsheet.hpp>
#include <com/sun/star/sheet/XSpreadsheetView.hpp>
#include <com/sun/star/sheet/XUsedAreaCursor.hpp>
#include <com/sun/star/sheet/XSheetCellCursor.hpp>
#include <com/sun/star/sheet/XCellRangeAddressable.hpp>
#include <com/sun/star/table/CellAddress.hpp>
#include <com/sun/star/table/CellContentType.hpp>
#include <com/sun/star/table/XCell.hpp>
#include <com/sun/star/table/XCellRange.hpp>
#include <com/sun/star/text/XText.hpp>
#include <com/sun/star/text/XTextRange.hpp>
#include <com/sun/star/view/XSelectionSupplier.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

using namespace ::com::sun::star;

namespace zirahai
{
namespace
{
double nowSeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

OUString column(sal_Int32 c)
{
    OUString s;
    ++c;
    while (c > 0) {
        const int r = (c - 1) % 26;
        s = OUString(sal_Unicode('A' + r)) + s;
        c = (c - 1) / 26;
    }
    return s;
}
OUString address(sal_Int32 col, sal_Int32 row) { return column(col) + N(row + 1); }

struct Cell
{
    Reference<sheet::XSpreadsheet> sheet;
    Reference<table::XCell> cell;
    sal_Int32 col = -1, row = -1;
};

// The cell the person is on
Cell current(Panel &p)
{
    Cell c;
    Reference<sheet::XSpreadsheetView> view(p.controller(), UNO_QUERY);
    Reference<view::XSelectionSupplier> sel(p.controller(), UNO_QUERY);
    if (!view.is() || !sel.is()) return c;
    c.sheet = view->getActiveSheet();
    Reference<sheet::XCellRangeAddressable> ra(sel->getSelection(), UNO_QUERY);
    if (!ra.is()) return c;
    const table::CellRangeAddress a = ra->getRangeAddress();
    c.col = a.StartColumn;
    c.row = a.StartRow;
    c.cell = c.sheet->getCellByPosition(c.col, c.row);
    return c;
}

OUString show(const Any &v)
{
    double d;
    OUString s;
    if (v >>= s) return s;
    if (v >>= d) {
        char buf[64];
        if (std::fabs(d - std::round(d)) < 1e-9 && std::fabs(d) < 1e15) std::snprintf(buf, sizeof buf, "%.0f", d);
        else std::snprintf(buf, sizeof buf, "%g", d);
        return S(buf);
    }
    return OUString();
}

// What was handed, for checking a formula against it: the rows and columns,
// each row's label (its first text) and the rows with numbers
struct Handed2
{
    sal_Int32 r0 = 0, r1 = -1, c1 = -1;
    std::map<sal_Int32, OUString> labels;
    std::set<sal_Int32> numbers;
};

// The labels and numbers around the cell, on this sheet only: ABOVE rows
// above it, BELOW below it (both within the used area), the columns from A
// to COLS right of it. One line a row, text in quotes:
//   Row 4: A4 = "Stage and sound", B4 = 1200, F4 = 12400
// and the count of cells handed.
OUString area(const Cell &c, sal_Int32 above, sal_Int32 below, sal_Int32 cols, int *cells, sal_Int32 *firstRow, sal_Int32 *lastRow,
              Handed2 *info = nullptr);

// For a formula: the 20 rows above (and 3 below) the cell, the columns of the table it's in
OUString nearby(const Cell &c, int *cells, sal_Int32 *firstRow, sal_Int32 *lastRow, Handed2 *info)
{
    return area(c, 20, 3, 10, cells, firstRow, lastRow, info);
}

OUString area(const Cell &c, sal_Int32 above, sal_Int32 below, sal_Int32 cols, int *cells, sal_Int32 *firstRow, sal_Int32 *lastRow, Handed2 *info)
{
    *cells = 0;
    Reference<sheet::XSheetCellCursor> cur = c.sheet->createCursor();
    Reference<sheet::XUsedAreaCursor> used(cur, UNO_QUERY);
    sal_Int32 maxCol = c.col + 2, maxRow = c.row + below;
    if (used.is()) {
        used->gotoEndOfUsedArea(false);
        Reference<sheet::XCellRangeAddressable> ra(cur, UNO_QUERY);
        if (ra.is()) {
            maxCol = std::max(maxCol, ra->getRangeAddress().EndColumn);
            maxRow = std::min(maxRow, std::max(c.row, ra->getRangeAddress().EndRow));
        }
    }
    maxCol = std::min<sal_Int32>(maxCol, c.col + cols);
    const sal_Int32 r0 = std::max<sal_Int32>(0, c.row - above), c0 = 0;
    *firstRow = r0;
    *lastRow = maxRow;
    Reference<sheet::XCellRangeData> data(c.sheet->getCellRangeByPosition(c0, r0, maxCol, maxRow), UNO_QUERY);
    OUStringBuffer b;
    if (!data.is()) return OUString();
    if (info) {
        info->r0 = r0;
        info->r1 = maxRow;
        info->c1 = maxCol;
    }
    const Sequence<Sequence<Any>> rows = data->getDataArray();
    for (sal_Int32 r = 0; r < rows.getLength(); ++r) {
        OUStringBuffer line;
        for (sal_Int32 k = 0; k < rows[r].getLength(); ++k) {
            const Any &v = rows[r][k];
            const OUString shown = show(v);
            if (shown.isEmpty() || (r0 + r == c.row && c0 + k == c.col)) continue;
            OUString text;
            const bool isText = (v >>= text);
            if (line.getLength()) line.append(S(", "));
            line.append(address(c0 + k, r0 + r) + S(" = ") +
                        (isText ? S("\"") + shown.copy(0, std::min<sal_Int32>(shown.getLength(), 80)) + S("\"") : shown));
            if (info) {
                if (isText && !info->labels.count(r0 + r)) info->labels[r0 + r] = shown;
                if (!isText) info->numbers.insert(r0 + r);
            }
            ++*cells;
        }
        if (line.getLength()) b.append(S("Row ") + N(r0 + r + 1) + S(": ") + line.makeStringAndClear() + S("\n"));
    }
    return b.makeStringAndClear();
}

// Commas between arguments become Calc's own separators (setFormula reads
// the API's grammar: English names, semicolons); quoted text stays as it is
OUString apiFormula(const OUString &f)
{
    OUStringBuffer b;
    bool quoted = false;
    for (sal_Int32 i = 0; i < f.getLength(); ++i) {
        const sal_Unicode c = f[i];
        if (c == '"') quoted = !quoted;
        b.append(!quoted && c == ',' ? sal_Unicode(';') : c);
    }
    return b.makeStringAndClear();
}

// Calc's error numbers, as the cell shows them
OUString errorName(sal_Int32 e)
{
    switch (e) {
    case 532: return S("#DIV/0!");
    case 503: return S("#NUM!");
    case 504: return S("Err:504 (a wrong argument)");
    case 519: return S("#VALUE!");
    case 524: return S("#REF!");
    case 525: return S("#NAME?");
    case 522: return S("Err:522 (a circular reference)");
    case 523: return S("Err:523");
    case 32767: return S("#N/A");
    default: return S("Err:") + N(e);
    }
}

OUString errorWhy(sal_Int32 e)
{
    switch (e) {
    case 532: return S(" It divides by a cell that's empty or 0.");
    case 525: return S(" It uses a name Calc doesn't know.");
    case 524: return S(" It points at a cell that isn't there.");
    case 519: return S(" It does sums with words.");
    default: return OUString();
    }
}

// The answer: the formula line, then "- " lines
void parseFormula(const OUString &answer, OUString *formula, std::vector<OUString> *steps, OUString *cant)
{
    sal_Int32 i = 0;
    const OUString a = answer.replaceAll(S("\r"), OUString());
    while (i <= a.getLength()) {
        sal_Int32 nl = a.indexOf('\n', i);
        if (nl < 0) nl = a.getLength();
        OUString line = a.copy(i, nl - i).trim();
        i = nl + 1;
        if (line.startsWith(S("```"))) continue;
        line = line.replaceAll(S("`"), OUString());
        if (line.isEmpty()) continue;
        if (formula->isEmpty() && cant->isEmpty() && (line.startsWithIgnoreAsciiCase(S("I can't")) || line.startsWithIgnoreAsciiCase(S("I can’t")))) {
            *cant = line;
            continue;
        }
        if (formula->isEmpty() && line.startsWith(S("="))) {
            *formula = line;
            continue;
        }
        if (line.startsWith(S("- ")) || line.startsWith(S("* "))) steps->push_back(line.copy(2).trim());
        else if (!formula->isEmpty()) steps->push_back(line);
    }
}

// The cells a formula refers to, as ranges (one cell is a range of one);
// OTHER: it names another sheet
struct Range
{
    sal_Int32 c0, r0, c1, r1;
};
std::vector<Range> references(const OUString &f, bool *other)
{
    std::vector<Range> out;
    *other = false;
    const sal_Int32 n = f.getLength();
    auto isLetter = [](sal_Unicode ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'); };
    auto isDigit = [](sal_Unicode ch) { return ch >= '0' && ch <= '9'; };
    // One reference at J: [$]letters[$]digits, not part of a longer name, not a function
    auto ref = [&](sal_Int32 &j, sal_Int32 &col, sal_Int32 &row) {
        sal_Int32 k = j;
        if (k < n && f[k] == '$') ++k;
        const sal_Int32 l0 = k;
        while (k < n && isLetter(f[k])) ++k;
        if (k == l0 || k - l0 > 3) return false;
        const OUString letters = f.copy(l0, k - l0).toAsciiUpperCase();
        if (k < n && f[k] == '$') ++k;
        const sal_Int32 d0 = k;
        while (k < n && isDigit(f[k])) ++k;
        if (k == d0 || (k < n && (f[k] == '(' || isLetter(f[k]) || f[k] == '_'))) return false;
        col = 0;
        for (sal_Int32 i = 0; i < letters.getLength(); ++i) col = col * 26 + (letters[i] - 'A' + 1);
        --col;
        row = f.copy(d0, k - d0).toInt32() - 1;
        j = k;
        return true;
    };
    bool quoted = false;
    sal_Int32 i = 0;
    while (i < n) {
        const sal_Unicode ch = f[i];
        if (ch == '"') quoted = !quoted;
        if (quoted || (i > 0 && (isLetter(f[i - 1]) || isDigit(f[i - 1]) || f[i - 1] == '_'))) {
            ++i;
            continue;
        }
        sal_Int32 j = i, c0 = 0, r0 = 0;
        if ((isLetter(ch) || ch == '$') && ref(j, c0, r0)) {
            if (i > 0 && (f[i - 1] == '.' || f[i - 1] == '!')) *other = true;
            Range r{c0, r0, c0, r0};
            sal_Int32 c1 = 0, r1 = 0, k = j + 1;
            if (j < n && f[j] == ':' && ref(k, c1, r1)) {
                r = {std::min(c0, c1), std::min(r0, r1), std::max(c0, c1), std::max(r0, r1)};
                j = k;
            }
            out.push_back(r);
            i = j;
            continue;
        }
        ++i;
    }
    return out;
}

OUString rangeName(const Range &r)
{
    return r.c0 == r.c1 && r.r0 == r.r1 ? address(r.c0, r.r0) : address(r.c0, r.r0) + S(":") + address(r.c1, r.r1);
}

bool isTotal(const OUString &label)
{
    const OUString l = label.toAsciiLowerCase();
    return l.indexOf("total") >= 0 || l == "sum" || l.startsWith(S("sum ")) || l.startsWith(S("grand "));
}

// What makes a formula wrong before it's even tried: the cell it goes into,
// cells that weren't handed, another sheet
OUString formulaProblem(const OUString &f, const Cell &at, const Handed2 &h)
{
    bool other = false;
    const std::vector<Range> refs = references(f, &other);
    if (other) return S("it uses another sheet, which wasn't handed");
    for (const Range &r : refs) {
        if (at.col >= r.c0 && at.col <= r.c1 && at.row >= r.r0 && at.row <= r.r1)
            return S("it uses ") + address(at.col, at.row) + S(", the cell the formula goes into");
        if (r.r0 < h.r0 || r.r1 > h.r1 || r.c1 > h.c1)
            return S("it uses ") + rangeName(r) + S(", which wasn't handed (rows ") + N(h.r0 + 1) + S("–") + N(h.r1 + 1) + S(" were)");
    }
    return OUString();
}

// Worth a look: a sum over a Total row and the rows it adds up already
// (TOTAL: then, asked again once), or over two parts of the sheet (costs,
// then income: only flagged, it may be meant)
OUString formulaFlag(const OUString &f, const Handed2 &h, bool *total = nullptr)
{
    bool other = false;
    if (total) *total = false;
    for (const Range &r : references(f, &other)) {
        if (r.r0 == r.r1) continue;
        for (sal_Int32 row = r.r0; row <= r.r1; ++row) {
            const auto l = h.labels.find(row);
            if (l != h.labels.end() && isTotal(l->second) && h.numbers.count(row) && row > r.r0) {
                if (total) *total = true;
                return S("it adds up row ") + N(row + 1) + S(" (“") + l->second + S("”), a total already, with the rows above it");
            }
        }
        // A heading (a label, no numbers) between rows with numbers: two parts of the sheet
        sal_Int32 firstNum = -1, lastNum = -1;
        for (sal_Int32 row = r.r0; row <= r.r1; ++row)
            if (h.numbers.count(row)) {
                if (firstNum < 0) firstNum = row;
                lastNum = row;
            }
        for (sal_Int32 row = firstNum + 1; firstNum >= 0 && row < lastNum; ++row) {
            const auto l = h.labels.find(row);
            if (l != h.labels.end() && !h.numbers.count(row))
                return S("it mixes two parts of the sheet: “") + l->second + S("” starts at row ") + N(row + 1);
        }
    }
    return OUString();
}

OUString bullets(const std::vector<OUString> &steps)
{
    OUStringBuffer b;
    for (const OUString &s : steps) b.append(S("• ") + s + S("\n"));
    return b.makeStringAndClear().trim();
}

// ===================================================================================
// Formula from words
// ===================================================================================
class FormulaSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_what = u.label(S("What should this cell work out?"), Ui::Heading);
        m_words = u.edit(2);
        m_go = u.button(S("✦ Write the formula"), S("go"), true);
        m_hint = u.label(S("It's handed your words and the labels and numbers around the cell, nothing else."), Ui::Muted);
        m_card = u.cardBegin(Ui::Ai);
        m_title = u.label(OUString(), Ui::CardTitle);
        m_formula = u.label(OUString(), Ui::CardBody);
        m_body = u.label(OUString(), Ui::CardBody);
        m_handed = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_keep = u.button(S("✓ Keep"), S("keep"), true);
        u.sameRow(0);
        m_undo = u.button(S("Undo"), S("undo"));
        u.sameRow(0);
        m_again = u.button(S("Try again"), S("again"));
        m_retry = u.button(S("Try again"), S("again"), true);
        u.sameRow(0);
        m_anyway = u.button(S("Write anyway"), S("anyway"));
        m_note = u.label(S("Calc has no change marks for formulas, so Keep or Undo is the panel's own; Ctrl+Z works too."), Ui::Small);
        show(Idle);
        selectionChanged();
    }

    void shown() override
    {
        refresh();
        selectionChanged();
    }

    void selectionChanged() override
    {
        if (m_mode != Idle && m_mode != Blocked) return;
        const Cell c = current(P);
        if (c.cell.is()) P.ui().setText(m_what, S("What should ") + address(c.col, c.row) + S(" work out?"));
        P.relayout();
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") refresh();
            else P.openSettings();
        } else if (cmd == "go") {
            start();
        } else if (cmd == "stop") {
            if (m_answer) m_answer->stop();
        } else if (cmd == "keep") {
            finish("kept");
        } else if (cmd == "undo") {
            Reference<document::XUndoManager> u = undoManager(P.model());
            if (u.is() && u->isUndoPossible() && u->getCurrentUndoActionTitle() == S("Professor: formula")) u->undo();
            finish("undone");
        } else if (cmd == "again") {
            if (m_mode == Written) {
                Reference<document::XUndoManager> u = undoManager(P.model());
                if (u.is() && u->isUndoPossible() && u->getCurrentUndoActionTitle() == S("Professor: formula")) u->undo();
                if (m_answer) m_answer->used("undone");
                m_answer.reset();
            }
            start();
        } else if (cmd == "anyway") {
            write(true);
        }
    }

    bool run(const OUString &action) override
    {
        if (action != "formula") return false;
        P.ui().focus(m_words);
        return true;
    }

    void closing() override
    {
        if (m_answer) m_answer->cancel();
        m_answer.reset();
    }

    void answerTokens(const OUString &t) override
    {
        m_text += t;
        P.ui().setText(m_title, S("✦ ") + (m_try > 0 ? S("Second try") : S("Working it out")) + S(" · ") + N(int(nowSeconds() - m_started)) + S(" s"));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        m_f = OUString();
        m_steps.clear();
        OUString cant;
        parseFormula(m_text, &m_f, &m_steps, &cant);
        if (m_f.isEmpty()) {
            if (m_try == 0 && cant.isEmpty()) {
                retry(S("there was no formula on the first line"));
                return;
            }
            failed(cant.isEmpty() ? S("It didn't give a formula.") : cant);
            return;
        }
        // Checked before it's tried: the cell it goes into, cells not handed,
        // a Total row added to the rows it adds up already
        bool total = false;
        const OUString flagged = formulaFlag(m_f, m_handed2, &total);
        OUString problem = formulaProblem(m_f, m_cell, m_handed2);
        if (problem.isEmpty() && total) problem = flagged;
        if (!problem.isEmpty()) {
            if (m_try == 0) {
                retry(problem);
                return;
            }
            m_problem = problem;
        }
        write(false);
    }

    void answerFailed(const OUString &why) override { failed(why); }

private:
    enum Mode { Idle, Working, Written, Error, Blocked };

    void refresh()
    {
        const Json &s = P.status(true);
        if (!blocked(s).isEmpty()) {
            m_state.show(P.ui(), s, "formula");
            show(Blocked);
        } else if (!s["office"]["calc"].truthy() && s.has("office")) {
            m_state.show(P.ui(), s, "formula");
            P.ui().setVisible(m_state.card, m_state.end, true);
            P.ui().setText(m_state.title, S("Formulas are switched off"));
            P.ui().setText(m_state.body, S("The professor's formulas in Calc are switched off in Control Panel › Professor."));
            show(Blocked);
        } else {
            P.ui().setVisible(m_state.card, m_state.end, false);
            if (m_mode == Blocked) show(Idle);
        }
    }

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        u.setVisible(m_what, m_go, m != Blocked);
        u.setEnabled(m_go, m == Idle || m == Error);
        u.setVisible(m_hint, m == Idle);
        u.setVisible(m_card, m_cardEnd, m == Working || m == Written || m == Error);
        u.setVisible(m_stop, m == Working);
        u.setVisible(m_keep, m == Written);
        u.setVisible(m_undo, m == Written);
        u.setVisible(m_again, m == Written);
        u.setVisible(m_retry, m == Error);
        u.setVisible(m_anyway, m == Error && !m_f.isEmpty());
        u.setVisible(m_note, m == Written);
        u.setTone(m_card, m == Error ? Ui::Bad : Ui::Ai);
        P.relayout();
    }

    void start()
    {
        refresh();
        if (m_mode == Blocked) return;
        const OUString words = P.ui().text(m_words).trim();
        if (words.isEmpty()) {
            P.ui().focus(m_words);
            return;
        }
        m_cell = current(P);
        if (!m_cell.cell.is()) return;
        int cells = 0;
        sal_Int32 r0 = 0, r1 = 0;
        m_handed2 = Handed2();
        const OUString around = nearby(m_cell, &cells, &r0, &r1, &m_handed2);
        const OUString where = address(m_cell.col, m_cell.row);
        m_text = OUString();
        m_problem = OUString();
        m_try = 0;
        m_started = nowSeconds();
        if (m_answer) m_answer->cancel();
        m_handedList = {{"request", "Your words", words.getLength()}, {"cells", U8(S("Labels and numbers in rows ") + N(r0 + 1) + S("–") + N(r1 + 1)), cells}};
        m_request = S("The cell for the formula: ") + where + S(" (empty; the formula can't use it).\nWhat it should work out, in the person's words:\n") +
                    between("request", words) + S("\nThe cells around it, row by row (text in quotes):\n") + between("cells", around);
        m_answer = Answer::ask(P.ctx(), askLine("formula", "office-formula", m_handedList, {{"user", m_request}}), this);
        P.ui().setText(m_title, S("✦ Working it out"));
        P.ui().setText(m_formula, OUString());
        P.ui().setText(m_body, OUString());
        P.ui().setText(m_handed, S("Handed: your words and rows ") + N(r0 + 1) + S("–") + N(r1 + 1) + S(" around the cell (") + N(cells) + S(" cells)"));
        show(Working);
    }

    void write(bool anyway)
    {
        if (!m_cell.cell.is()) return;
        Reference<document::XUndoManager> u = undoManager(P.model());
        const OUString where = address(m_cell.col, m_cell.row);
        sal_Int32 err = 0;
        try {
            u->enterUndoContext(S("Professor: formula"));
            m_cell.cell->setFormula(apiFormula(m_f));
            u->leaveUndoContext();
            err = m_cell.cell->getError();
        } catch (const uno::Exception &e) {
            failed(S("Calc didn't take it: ") + e.Message);
            return;
        }
        if (err != 0 && !anyway) {
            // A formula that comes out as an error isn't written: asked once
            // more, saying which error; a second one is shown, not written
            if (u->isUndoPossible() && u->getCurrentUndoActionTitle() == S("Professor: formula")) u->undo();
            if (m_try == 0) {
                retry(S("it gave ") + errorName(err) + errorWhy(err));
                return;
            }
            P.ui().setText(m_title, S("⚠ Not written: it gave ") + errorName(err));
            P.ui().setText(m_formula, S("Its formula, not written: ") + m_f);
            P.ui().setText(m_body, errorWhy(err) + (m_steps.empty() ? OUString() : S("\n") + bullets(m_steps)));
            if (m_answer) m_answer->used("not written");
            show(Error);
            return;
        }
        Reference<text::XTextRange> shown(m_cell.cell, UNO_QUERY);
        const OUString value = shown.is() ? shown->getString() : OUString();
        const OUString flag = !m_problem.isEmpty() ? m_problem : formulaFlag(m_f, m_handed2);
        P.ui().setText(m_title, S("✦ How it works · ") + N(int(nowSeconds() - m_started + 0.5)) + S(" s") + (m_try > 0 ? S(" · second try") : OUString()));
        P.ui().setText(m_formula, S("Written into ") + where + S(": ") + m_f + (value.isEmpty() ? OUString() : S("  → shows ") + value));
        P.ui().setText(m_body, (flag.isEmpty() ? OUString() : S("Check before you keep it: ") + flag + S(".\n")) + bullets(m_steps));
        show(Written);
        if (!flag.isEmpty()) P.ui().setTone(m_card, Ui::Warn);
    }

    // The second try: the first answer and what was wrong with it
    void retry(const OUString &problem)
    {
        m_try = 1;
        if (m_answer) m_answer->used("tried again");
        const std::vector<Message> msgs{{"user", m_request}, {"assistant", m_text},
                                        {"user", S("That formula is wrong: ") + problem + S(". Write it again from the cells handed: the formula alone on the "
                                                                                          "first line, then the \"- \" lines.")}};
        m_text = OUString();
        m_f = OUString();
        m_steps.clear();
        m_answer = Answer::ask(P.ctx(), askLine("formula", "office-formula", m_handedList, msgs, 1), this);
        P.ui().setText(m_title, S("✦ Trying again: ") + problem);
        P.ui().setText(m_formula, OUString());
        P.ui().setText(m_body, OUString());
        show(Working);
    }

    void failed(const OUString &why)
    {
        P.ui().setText(m_title, S("⚠ No formula"));
        P.ui().setText(m_formula, OUString());
        P.ui().setText(m_body, why + S("\nNothing was written."));
        m_f = OUString();
        if (m_answer) m_answer->used("not written");
        m_answer.reset();
        show(Error);
    }

    void finish(const char *used)
    {
        if (m_answer) m_answer->used(used);
        m_answer.reset();
        show(Idle);
        selectionChanged();
    }

    StateCard m_state;
    int m_what = -1, m_words = -1, m_go = -1, m_hint = -1, m_card = -1, m_title = -1, m_formula = -1, m_body = -1, m_handed = -1, m_cardEnd = -1;
    int m_stop = -1, m_keep = -1, m_undo = -1, m_again = -1, m_retry = -1, m_anyway = -1, m_note = -1;
    Mode m_mode = Idle;
    std::shared_ptr<Answer> m_answer;
    Cell m_cell;
    Handed2 m_handed2;
    std::vector<Handed> m_handedList;
    OUString m_text, m_f, m_request, m_problem;
    std::vector<OUString> m_steps;
    int m_try = 0;
    double m_started = 0;
};

// ===================================================================================
// Explain this formula
// ===================================================================================

// The cells a formula points at ("$F$8", "B3:E3"), with their labels
OUString usedCells(const Cell &c, const OUString &formula, int *count)
{
    *count = 0;
    OUStringBuffer b;
    sal_Int32 i = 0;
    const sal_Int32 n = formula.getLength();
    auto isLetter = [](sal_Unicode ch) { return ch >= 'A' && ch <= 'Z'; };
    auto isDigit = [](sal_Unicode ch) { return ch >= '0' && ch <= '9'; };
    auto ref = [&](sal_Int32 &j, sal_Int32 &col, sal_Int32 &row) {
        sal_Int32 k = j;
        if (k < n && formula[k] == '$') ++k;
        sal_Int32 cs = k;
        while (k < n && isLetter(formula[k])) ++k;
        if (k == cs || k - cs > 3) return false;
        col = 0;
        for (sal_Int32 t = cs; t < k; ++t) col = col * 26 + (formula[t] - 'A' + 1);
        --col;
        if (k < n && formula[k] == '$') ++k;
        sal_Int32 rs = k;
        while (k < n && isDigit(formula[k])) ++k;
        if (k == rs) return false;
        row = formula.copy(rs, k - rs).toInt32() - 1;
        j = k;
        return true;
    };
    bool quoted = false;
    while (i < n && *count < 40) {
        const sal_Unicode ch = formula[i];
        if (ch == '"') quoted = !quoted;
        if (quoted || (i > 0 && (isLetter(formula[i - 1]) || isDigit(formula[i - 1]) || formula[i - 1] == '.'))) {
            ++i;
            continue;
        }
        sal_Int32 j = i, c1, r1, c2, r2;
        if ((isLetter(ch) || ch == '$') && ref(j, c1, r1)) {
            c2 = c1;
            r2 = r1;
            if (j < n && formula[j] == ':') {
                sal_Int32 k = j + 1;
                if (ref(k, c2, r2)) j = k;
            }
            for (sal_Int32 r = r1; r <= r2 && *count < 40; ++r)
                for (sal_Int32 col = c1; col <= c2 && *count < 40; ++col) {
                    Reference<text::XTextRange> t(c.sheet->getCellByPosition(col, r), UNO_QUERY);
                    Reference<text::XTextRange> label(c.sheet->getCellByPosition(0, r), UNO_QUERY);
                    if (!t.is()) continue;
                    b.append(address(col, r) + S(": ") + t->getString());
                    if (col != 0 && label.is() && !label->getString().isEmpty()) b.append(S(" (row: ") + label->getString() + S(")"));
                    b.append(S("\n"));
                    ++*count;
                }
            i = j;
            continue;
        }
        ++i;
    }
    return b.makeStringAndClear();
}

class ExplainSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_cellLabel = u.label(OUString(), Ui::Body);
        m_go = u.button(S("✦ Explain it"), S("go"), true);
        m_card = u.cardBegin(Ui::Ai);
        m_title = u.label(OUString(), Ui::CardTitle);
        m_body = u.label(OUString(), Ui::CardBody);
        m_handed = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_copy = u.button(S("Copy"), S("copy"));
        u.sameRow(0);
        m_comment = u.button(S("Add as a comment"), S("comment"));
        m_note = u.label(S("Nothing in the sheet changes; you can copy the explanation or add it as the cell's comment."), Ui::Small);
        show(Idle);
        selectionChanged();
    }

    void shown() override
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "explain")) show(Blocked);
        else if (m_mode == Blocked) show(Idle);
        selectionChanged();
    }

    void selectionChanged() override
    {
        if (m_mode == Working) return;
        m_cell = current(P);
        OUString f;
        if (m_cell.cell.is()) f = m_cell.cell->getFormula();
        if (!f.startsWith(S("="))) f = OUString();
        P.ui().setText(m_cellLabel, !m_cell.cell.is() ? S("Pick a cell with a formula.")
                                    : f.isEmpty()      ? address(m_cell.col, m_cell.row) + S(" has no formula.")
                                                       : address(m_cell.col, m_cell.row) + S(": ") + f);
        P.ui().setEnabled(m_go, !f.isEmpty());
        m_formulaText = f;
        P.relayout();
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") shown();
            else P.openSettings();
        } else if (cmd == "go") {
            start();
        } else if (cmd == "copy") {
            copyText(P.ctx(), m_last);
            if (m_answer) m_answer->used("copied");
        } else if (cmd == "comment") {
            try {
                Reference<sheet::XSheetAnnotationsSupplier> as(m_asked.sheet, UNO_QUERY);
                table::CellAddress a;
                a.Sheet = 0;
                Reference<sheet::XCellAddressable> ca(m_asked.cell, UNO_QUERY);
                if (ca.is()) a = ca->getCellAddress();
                if (as.is()) as->getAnnotations()->insertNew(a, m_last);
                if (m_answer) m_answer->used("commented");
            } catch (...) {
            }
        }
    }

    bool run(const OUString &action) override
    {
        if (action != "explain") return false;
        selectionChanged();
        start();
        return true;
    }

    void closing() override
    {
        if (m_answer) m_answer->cancel();
        m_answer.reset();
    }

    void answerTokens(const OUString &t) override
    {
        m_text += t;
        P.ui().setText(m_body, m_text.trim());
        P.ui().setText(m_title, S("✦ What ") + address(m_asked.col, m_asked.row) + S(" does · ") + N(int(nowSeconds() - m_started)) + S(" s"));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        OUString f, cant;
        std::vector<OUString> steps;
        parseFormula(S("=x\n") + m_text, &f, &steps, &cant);
        m_last = bullets(steps);
        if (m_last.isEmpty()) m_last = m_text.trim();
        P.ui().setText(m_title, S("✦ What ") + address(m_asked.col, m_asked.row) + S(" does · ") + N(int(nowSeconds() - m_started + 0.5)) + S(" s"));
        P.ui().setText(m_body, m_last);
        show(Done);
    }

    void answerFailed(const OUString &why) override
    {
        P.ui().setText(m_title, S("⚠ It couldn't explain it"));
        P.ui().setText(m_body, why);
        m_answer.reset();
        show(Done);
        P.ui().setTone(m_card, Ui::Bad);
    }

private:
    enum Mode { Idle, Working, Done, Blocked };

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        u.setVisible(m_cellLabel, m_go, m != Blocked);
        u.setVisible(m_card, m_cardEnd, m == Working || m == Done);
        u.setVisible(m_copy, m == Done);
        u.setVisible(m_comment, m == Done);
        u.setVisible(m_note, m == Done);
        u.setTone(m_card, Ui::Ai);
        P.relayout();
    }

    void start()
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "explain")) {
            show(Blocked);
            return;
        }
        if (m_formulaText.isEmpty() || !m_cell.cell.is()) return;
        m_asked = m_cell;
        int count = 0;
        const OUString cells = usedCells(m_cell, m_formulaText, &count);
        Reference<text::XTextRange> shown(m_cell.cell, UNO_QUERY);
        const OUString value = shown.is() ? shown->getString() : OUString();
        m_text = OUString();
        m_started = nowSeconds();
        if (m_answer) m_answer->cancel();
        const OUString where = address(m_cell.col, m_cell.row);
        m_answer = Answer::ask(P.ctx(),
                               askLine("explain", "office-explain",
                                       {{"formula", U8(S("The formula in ") + where), m_formulaText.getLength()}, {"cells", "The cells it uses", count}},
                                       {{"user", S("The formula in ") + where + S(" (it shows ") + value + S("):\n") + between("formula", m_formulaText) +
                                                     S("\nThe cells it uses:\n") + between("cells", cells)}}),
                               this);
        P.ui().setText(m_title, S("✦ What ") + where + S(" does"));
        P.ui().setText(m_body, S("…"));
        P.ui().setText(m_handed, S("Handed: the formula and the ") + N(count) + (count == 1 ? S(" cell it uses") : S(" cells it uses")));
        show(Working);
    }

    StateCard m_state;
    int m_cellLabel = -1, m_go = -1, m_card = -1, m_title = -1, m_body = -1, m_handed = -1, m_cardEnd = -1, m_copy = -1, m_comment = -1, m_note = -1;
    Mode m_mode = Idle;
    std::shared_ptr<Answer> m_answer;
    Cell m_cell, m_asked;
    OUString m_formulaText, m_text, m_last;
    double m_started = 0;
};
}

// ===================================================================================
// Ask about this sheet
// ===================================================================================
class SheetSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_what = u.label(OUString(), Ui::Muted);
        m_question = u.edit(2);
        m_ask = u.button(S("✦ Ask"), S("ask"), true);
        m_card = u.cardBegin(Ui::Ai);
        m_title = u.label(OUString(), Ui::CardTitle);
        m_body = u.label(OUString(), Ui::CardBody);
        m_handed = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_copy = u.button(S("Copy"), S("copy"));
        m_note = u.label(S("Only this sheet's cells near the one you're on go, never other sheets; nothing in the sheet changes."), Ui::Small);
        show(Idle);
        selectionChanged();
    }

    void shown() override
    {
        const Json &s = P.status(true);
        bool b = m_state.show(P.ui(), s, "sheet");
        if (!b && s.has("office") && !s["office"]["calc"].truthy()) {
            P.ui().setVisible(m_state.card, m_state.end, true);
            P.ui().setText(m_state.title, S("Calc is switched off (see above)"));
            b = true;
        }
        if (b) show(Blocked);
        else if (m_mode == Blocked) show(Idle);
        selectionChanged();
    }

    void selectionChanged() override
    {
        if (m_mode == Working) return;
        const Cell c = current(P);
        if (!c.cell.is()) return;
        int n = 0;
        sal_Int32 r0 = 0, r1 = 0;
        area(c, 40, 40, 26, &n, &r0, &r1);
        P.ui().setText(m_what, S("It hands the labels and numbers of this sheet near ") + address(c.col, c.row) + S(": rows ") + N(r0 + 1) +
                                   S("–") + N(r1 + 1) + S(", ") + N(n) + (n == 1 ? S(" cell.") : S(" cells.")));
        P.relayout();
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") shown();
            else P.openSettings();
        } else if (cmd == "ask") {
            start();
        } else if (cmd == "stop") {
            if (m_answer) m_answer->stop();
        } else if (cmd == "copy") {
            copyText(P.ctx(), m_last);
            if (m_answer) m_answer->used("copied");
        }
    }

    bool run(const OUString &action) override
    {
        if (action != "sheet") return false;
        P.ui().focus(m_question);
        return true;
    }

    void closing() override
    {
        if (m_answer) m_answer->cancel();
        m_answer.reset();
    }

    void answerTokens(const OUString &t) override
    {
        m_text += t;
        P.ui().setText(m_body, m_prefix + m_text.trim());
        P.ui().setText(m_title, S("✦ Answer · ") + N(int(nowSeconds() - m_started)) + S(" s"));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        m_last = m_text.trim();
        P.ui().setText(m_title, S("✦ Answer · ") + N(int(nowSeconds() - m_started + 0.5)) + S(" s"));
        P.ui().setText(m_body, m_prefix + m_last);
        show(Done);
    }

    void answerFailed(const OUString &why) override
    {
        P.ui().setText(m_title, S("⚠ It couldn't answer"));
        P.ui().setText(m_body, why);
        m_answer.reset();
        show(Done);
        P.ui().setTone(m_card, Ui::Bad);
    }

private:
    enum Mode { Idle, Working, Done, Blocked };

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        u.setVisible(m_what, m_ask, m != Blocked);
        u.setEnabled(m_ask, m != Working);
        u.setVisible(m_card, m_cardEnd, m == Working || m == Done);
        u.setVisible(m_stop, m == Working);
        u.setVisible(m_copy, m == Done && !m_last.isEmpty());
        u.setVisible(m_note, m == Done);
        if (m != Done) u.setTone(m_card, Ui::Ai);
        P.relayout();
    }

    void start()
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "sheet")) {
            show(Blocked);
            return;
        }
        const OUString q = P.ui().text(m_question).trim();
        if (q.isEmpty()) {
            P.ui().focus(m_question);
            return;
        }
        const Cell c = current(P);
        if (!c.cell.is()) return;
        int n = 0;
        sal_Int32 r0 = 0, r1 = 0;
        const OUString cells = area(c, 40, 40, 26, &n, &r0, &r1);
        Reference<container::XNamed> named(c.sheet, UNO_QUERY);
        const OUString sheetName = named.is() ? named->getName() : S("this sheet");
        m_text = OUString();
        m_last = OUString();
        m_prefix = S("You: ") + q + S("\n\n");
        m_started = nowSeconds();
        if (m_answer) m_answer->cancel();
        const std::string label = U8(S("Cells of “") + sheetName + S("” near ") + address(c.col, c.row));
        m_answer = Answer::ask(P.ctx(),
                               askLine("sheet", "office-sheet", {{"request", "Your question", q.getLength()}, {"cells", label, n}},
                                       {{"user", S("The sheet “") + sheetName + S("”, the person is on ") + address(c.col, c.row) +
                                                     S(". Its cells, row by row (text in quotes):\n") + between("cells", cells) + S("\nThe question:\n") +
                                                     between("question", q)}}),
                               this);
        P.ui().setText(m_title, S("✦ Answer"));
        P.ui().setText(m_body, m_prefix + S("…"));
        P.ui().setText(m_handed, S("Handed: your question and ") + N(n) + S(" cells of “") + sheetName + S("”, rows ") + N(r0 + 1) + S("–") + N(r1 + 1) +
                                     S("; no other sheets"));
        P.ui().setText(m_question, OUString());
        show(Working);
    }

    StateCard m_state;
    int m_what = -1, m_question = -1, m_ask = -1, m_card = -1, m_title = -1, m_body = -1, m_handed = -1, m_cardEnd = -1, m_stop = -1, m_copy = -1, m_note = -1;
    Mode m_mode = Idle;
    std::shared_ptr<Answer> m_answer;
    OUString m_text, m_last, m_prefix;
    double m_started = 0;
};

std::unique_ptr<Section> makeSheetSection(Panel &p) { return std::unique_ptr<Section>(new SheetSection(p)); }
std::unique_ptr<Section> makeFormulaSection(Panel &p) { return std::unique_ptr<Section>(new FormulaSection(p)); }
std::unique_ptr<Section> makeExplainSection(Panel &p) { return std::unique_ptr<Section>(new ExplainSection(p)); }
}
