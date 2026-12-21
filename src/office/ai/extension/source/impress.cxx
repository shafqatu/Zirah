// Zirah AI in Impress: slides from an outline (board OfficeAIImpress). A few
// lines become a plan shown in the panel first; Make slides adds them after
// the current slide with the presentation's own master and layouts, in one
// Undo step. Facts it wasn't given stay as [brackets].
#include "panel.hxx"
#include "textops.hxx"

#include <com/sun/star/beans/XPropertySet.hpp>
#include <com/sun/star/drawing/XDrawPage.hpp>
#include <com/sun/star/drawing/XDrawPages.hpp>
#include <com/sun/star/drawing/XDrawPagesSupplier.hpp>
#include <com/sun/star/drawing/XDrawView.hpp>
#include <com/sun/star/drawing/XShape.hpp>
#include <com/sun/star/lang/XServiceInfo.hpp>
#include <com/sun/star/drawing/XShapes.hpp>
#include <com/sun/star/presentation/XPresentationPage.hpp>
#include <com/sun/star/container/XIndexAccess.hpp>
#include <com/sun/star/text/XText.hpp>
#include <com/sun/star/view/XSelectionSupplier.hpp>
#include <com/sun/star/text/XTextRange.hpp>

#include <algorithm>
#include <chrono>

using namespace ::com::sun::star;

namespace zirahai
{
namespace
{
double nowSeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Slide
{
    OUString title;
    std::vector<OUString> points;
    OUString notes;
};

// "# Title" / "- point" / "Notes: …" blocks, and the ways small models write
// the same ("Slide 2: Title", "Points: 1. …", "2) …")
OUString afterNumber(const OUString &line)
{
    sal_Int32 i = 0;
    while (i < line.getLength() && line[i] >= '0' && line[i] <= '9') ++i;
    if (i == 0 || i >= line.getLength() || (line[i] != '.' && line[i] != ')')) return OUString();
    return line.copy(i + 1).trim();
}

std::vector<Slide> parsePlan(const OUString &answer)
{
    std::vector<Slide> out;
    sal_Int32 i = 0;
    const OUString a = answer.replaceAll(S("\r"), OUString());
    while (i <= a.getLength()) {
        sal_Int32 nl = a.indexOf('\n', i);
        if (nl < 0) nl = a.getLength();
        OUString line = a.copy(i, nl - i).trim().replaceAll(S("**"), OUString());
        i = nl + 1;
        if (line.isEmpty()) continue;
        OUString title;
        if (line.startsWith(S("#"))) {
            sal_Int32 h = 0;
            while (h < line.getLength() && line[h] == '#') ++h;
            title = line.copy(h).trim();
        } else if (line.startsWithIgnoreAsciiCase(S("Slide")) && line.indexOf(':') > 0 && line.indexOf(':') < 10) {
            title = line.copy(line.indexOf(':') + 1).trim();
        } else if (line.startsWithIgnoreAsciiCase(S("Title:"))) {
            title = line.copy(6).trim();
        }
        if (!title.isEmpty()) {
            if (title.startsWithIgnoreAsciiCase(S("Slide")) && title.indexOf(':') > 0 && title.indexOf(':') < 10)
                title = title.copy(title.indexOf(':') + 1).trim();
            Slide s;
            s.title = title;
            out.push_back(s);
            continue;
        }
        if (out.empty()) continue;
        if (line.startsWithIgnoreAsciiCase(S("Points:"))) line = line.copy(7).trim();
        if (line.startsWithIgnoreAsciiCase(S("Notes:"))) {
            out.back().notes = line.copy(6).trim();
        } else if (line.startsWith(S("- ")) || line.startsWith(S("* ")) || line.startsWith(S("• "))) {
            out.back().points.push_back(line.copy(2).trim());
        } else if (!afterNumber(line).isEmpty()) {
            out.back().points.push_back(afterNumber(line));
        } else if (!out.back().notes.isEmpty()) {
            out.back().notes += S(" ") + line;
        }
    }
    out.erase(std::remove_if(out.begin(), out.end(), [](const Slide &s) { return s.title.isEmpty(); }), out.end());
    return out;
}

class SlidesSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_ask = u.label(S("A few lines, one for each slide"), Ui::Heading);
        m_lines = u.edit(5);
        m_countLabel = u.label(S("Slides"), Ui::Small);
        u.sameRow();
        m_eachLabel = u.label(S("Each slide"), Ui::Small);
        m_count = u.list({S("One for each line"), S("About 4"), S("About 6"), S("About 8")}, 0);
        u.sameRow();
        m_each = u.list({S("Title and 2 points"), S("Title and 3 points"), S("Title and 4 points")}, 1);
        m_notes = u.check(S("Write speaker notes too"), true);
        m_plan = u.button(S("✦ Plan the slides"), S("plan"), true);
        m_hint = u.label(S("It uses this presentation's own master and layouts, so new slides look like the first one."), Ui::Muted);
        m_card = u.cardBegin(Ui::Ai);
        m_title = u.label(OUString(), Ui::CardTitle);
        m_body = u.label(OUString(), Ui::CardBody);
        m_plain = u.label(OUString(), Ui::CardBody);
        m_meta = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_make = u.button(S("Make slides"), S("make"), true);
        u.sameRow(0);
        m_again = u.button(S("Try again"), S("again"));
        m_keep = u.button(S("✓ Keep"), S("keep"), true);
        u.sameRow(0);
        m_undo = u.button(S("Undo"), S("undo"));
        m_pictures = u.label(S("Pictures aren't made: the professor writes words only. Add your own from Insert › Image."), Ui::Small);
        show(Idle);
        m_state.show(u, P.status(), "slides");
    }

    void shown() override
    {
        const Json &s = P.status(true);
        bool b = m_state.show(P.ui(), s, "slides");
        if (!b && s.has("office") && !s["office"]["impress"].truthy()) {
            P.ui().setVisible(m_state.card, m_state.end, true);
            P.ui().setText(m_state.title, S("Slides are switched off"));
            P.ui().setText(m_state.body, S("The professor's slides in Impress are switched off in Control Panel › Professor."));
            b = true;
        }
        if (b) show(Blocked);
        else if (m_mode == Blocked) show(Idle);
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") shown();
            else P.openSettings();
        } else if (cmd == "plan" || cmd == "again") {
            plan();
        } else if (cmd == "stop") {
            if (m_answer) m_answer->stop();
        } else if (cmd == "make") {
            make();
        } else if (cmd == "keep") {
            finish("kept");
        } else if (cmd == "undo") {
            // The words go with the Undo step; the slides themselves too (Impress
            // doesn't record slides added through its API as an Undo step)
            Reference<document::XUndoManager> u = undoManager(P.model());
            if (u.is() && u->isUndoPossible() && u->getCurrentUndoActionTitle() == S("Professor: slides")) u->undo();
            Reference<drawing::XDrawPagesSupplier> dps(P.model(), UNO_QUERY);
            if (dps.is()) {
                Reference<drawing::XDrawPages> pages = dps->getDrawPages();
                for (const Reference<drawing::XDrawPage> &page : m_made) {
                    try {
                        pages->remove(page);
                    } catch (...) {
                    }
                }
            }
            m_made.clear();
            finish("undone");
        }
    }

    bool run(const OUString &action) override
    {
        if (action != "slides") return false;
        P.ui().focus(m_lines);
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
        const std::vector<Slide> so = parsePlan(m_text);
        P.ui().setText(m_title, S("✦ Planning · ") + N(int(so.size())) + S(" slides so far · ") + N(int(nowSeconds() - m_started)) + S(" s"));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        m_slides = parsePlan(m_text);
        // One slide for each line, each with its title: otherwise asked once
        // more, saying what was wrong; a second wrong plan is shown flagged
        OUString problem;
        if (m_expected > 0 && int(m_slides.size()) != m_expected)
            problem = S("it planned ") + N(int(m_slides.size())) + (m_slides.size() == 1 ? S(" slide") : S(" slides")) + S(" for ") + N(m_expected) +
                      S(" lines");
        if (!problem.isEmpty() && m_try == 0) {
            m_try = 1;
            if (m_answer) m_answer->used("tried again");
            const std::vector<Message> msgs{{"user", m_request}, {"assistant", m_text},
                                            {"user", S("That isn't right: ") + problem + S(". Do it again: exactly ") + N(m_expected) +
                                                         S(" slides, one for each line, in order, each starting with a line \"# \" and its title. Same form as before, nothing else.")}};
            m_text = OUString();
            m_answer = Answer::ask(P.ctx(), askLine("slides", "office-slides", handed(), msgs, 1), this);
            P.ui().setText(m_title, S("✦ Trying again: ") + problem);
            P.relayout();
            return;
        }
        if (m_slides.empty()) {
            P.ui().setText(m_title, S("⚠ No slides came back"));
            P.ui().setText(m_body, m_text.trim().isEmpty() ? S("Nothing came back.") : m_text.trim().copy(0, std::min<sal_Int32>(400, m_text.trim().getLength())));
            P.ui().setText(m_plain, OUString());
            P.ui().setTone(m_card, Ui::Bad);
            if (m_answer) m_answer->used("not written");
            m_answer.reset();
            show(Idle);
            P.ui().setVisible(m_card, m_cardEnd, true);
            P.relayout();
            return;
        }
        OUStringBuffer b;
        for (size_t i = 0; i < m_slides.size(); ++i) {
            b.append(N(sal_Int64(i) + m_after + 2) + S(". ") + m_slides[i].title + S("\n"));
            for (const OUString &p : m_slides[i].points) b.append(S("    • ") + p + S("\n"));
        }
        P.ui().setText(m_title, S("✦ ") + N(int(m_slides.size())) + S(" slides planned · ") + N(int(nowSeconds() - m_started + 0.5)) + S(" s") +
                                    (m_try > 0 ? S(" · second try") : OUString()));
        P.ui().setText(m_body, problem.isEmpty() ? S("Nothing is in the presentation yet. Facts it wasn't given were left as [brackets] for you.")
                                                 : S("Check before you make them: ") + problem + S(", on the second try too. Nothing is in the presentation yet."));
        P.ui().setText(m_plain, b.makeStringAndClear().trim());
        P.ui().setText(m_meta, d["modelName"].str());
        show(Planned);
        if (!problem.isEmpty()) P.ui().setTone(m_card, Ui::Warn);
    }

    void answerFailed(const OUString &why) override
    {
        P.ui().setText(m_title, S("⚠ It couldn't plan them"));
        P.ui().setText(m_body, why);
        P.ui().setText(m_plain, OUString());
        P.ui().setTone(m_card, Ui::Bad);
        m_answer.reset();
        show(Idle);
        P.ui().setVisible(m_card, m_cardEnd, true);
        P.relayout();
    }

private:
    enum Mode { Idle, Planning, Planned, Made, Blocked };

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        u.setVisible(m_ask, m_plan, m == Idle || m == Planning || m == Planned);
        u.setEnabled(m_plan, m == Idle);
        u.setVisible(m_hint, m == Idle);
        u.setVisible(m_card, m_cardEnd, m == Planning || m == Planned || m == Made);
        u.setVisible(m_plain, m == Planned);
        u.setVisible(m_stop, m == Planning);
        u.setVisible(m_make, m == Planned);
        u.setVisible(m_again, m == Planned);
        u.setVisible(m_keep, m == Made);
        u.setVisible(m_undo, m == Made);
        u.setVisible(m_pictures, m == Made);
        if (m != Idle) u.setTone(m_card, Ui::Ai);
        P.relayout();
    }

    sal_Int32 currentIndex()
    {
        Reference<drawing::XDrawView> v(P.controller(), UNO_QUERY);
        sal_Int16 n = 0;
        if (v.is()) prop(v->getCurrentPage(), "Number") >>= n;
        return std::max<sal_Int32>(0, n - 1);
    }

    void plan()
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "slides")) {
            show(Blocked);
            return;
        }
        const OUString lines = P.ui().text(m_lines).trim();
        if (lines.isEmpty()) {
            P.ui().focus(m_lines);
            return;
        }
        static const char *const counts[] = {"one slide for each line", "about 4 slides", "about 6 slides", "about 8 slides"};
        const int ci = std::clamp(P.ui().selected(m_count), 0, 3), ei = std::clamp(P.ui().selected(m_each), 0, 2);
        const bool notes = P.ui().checked(m_notes);
        m_after = currentIndex();
        m_expected = 0;
        if (ci == 0) {
            sal_Int32 i = 0;
            while (i <= lines.getLength()) {
                sal_Int32 nl = lines.indexOf('\n', i);
                if (nl < 0) nl = lines.getLength();
                if (!lines.copy(i, nl - i).trim().isEmpty()) ++m_expected;
                i = nl + 1;
            }
        }
        // Only the lines are handed, not the slides
        m_lineCount = lines.getLength();
        m_request = S("Plan slides from the lines between the markers.\n") + between("lines", lines) + S("\n\nMake ") +
                    (ci == 0 ? S("exactly ") + N(m_expected) + (m_expected == 1 ? S(" slide, one for the line") : S(" slides, one for each line, in order"))
                             : S(counts[ci])) +
                    S(", each with a title and at most ") + N(ei + 2) + S(" points.") +
                    (notes ? S(" Write speaker notes for each.") : S(" No speaker notes: leave out the Notes line."));
        m_text = OUString();
        m_try = 0;
        m_started = nowSeconds();
        if (m_answer) m_answer->cancel();
        m_answer = Answer::ask(P.ctx(), askLine("slides", "office-slides", handed(), {{"user", m_request}}), this);
        P.ui().setText(m_title, S("✦ Planning"));
        P.ui().setText(m_body, S("Nothing is in the presentation yet."));
        show(Planning);
    }

    void make()
    {
        Reference<drawing::XDrawPagesSupplier> dps(P.model(), UNO_QUERY);
        if (!dps.is()) return;
        Reference<drawing::XDrawPages> pages = dps->getDrawPages();
        Reference<document::XUndoManager> u = undoManager(P.model());
        const bool notes = P.ui().checked(m_notes);
        try {
            u->enterUndoContext(S("Professor: slides"));
            sal_Int32 at = m_after;
            m_made.clear();
            for (const Slide &s : m_slides) {
                Reference<drawing::XDrawPage> page = pages->insertNewByIndex(at++);
                m_made.push_back(page);
                // "Title, Content" (the presentation's own layout and master)
                setProp(page, "Layout", Any(sal_Int16(1)));
                OUStringBuffer pts;
                for (size_t k = 0; k < s.points.size(); ++k) {
                    if (k) pts.append(sal_Unicode('\n'));
                    pts.append(s.points[k]);
                }
                const OUString points = pts.makeStringAndClear();
                for (sal_Int32 i = 0; i < page->getCount(); ++i) {
                    Reference<lang::XServiceInfo> sd(page->getByIndex(i), UNO_QUERY);
                    Reference<text::XTextRange> t(sd, UNO_QUERY);
                    if (!sd.is() || !t.is()) continue;
                    if (sd->supportsService(S("com.sun.star.presentation.TitleTextShape"))) t->setString(s.title);
                    else if (sd->supportsService(S("com.sun.star.presentation.OutlinerShape")) || sd->supportsService(S("com.sun.star.presentation.SubtitleShape")))
                        t->setString(points);
                }
                Reference<presentation::XPresentationPage> pp(page, UNO_QUERY);
                if (notes && pp.is() && !s.notes.isEmpty()) {
                    Reference<drawing::XDrawPage> np = pp->getNotesPage();
                    for (sal_Int32 i = 0; np.is() && i < np->getCount(); ++i) {
                        Reference<lang::XServiceInfo> sd(np->getByIndex(i), UNO_QUERY);
                        Reference<text::XTextRange> t(sd, UNO_QUERY);
                        if (sd.is() && t.is() && sd->supportsService(S("com.sun.star.presentation.NotesShape"))) t->setString(s.notes);
                    }
                }
            }
            u->leaveUndoContext();
        } catch (const uno::Exception &e) {
            try {
                u->leaveUndoContext();
            } catch (...) {
            }
            P.ui().setText(m_title, S("⚠ It couldn't make the slides"));
            P.ui().setText(m_body, e.Message);
            P.ui().setTone(m_card, Ui::Bad);
            P.relayout();
            return;
        }
        const int n = int(m_slides.size());
        bool withNotes = false;
        for (const Slide &s : m_slides) withNotes = withNotes || !s.notes.isEmpty();
        P.ui().setText(m_title, S("✦ Made ") + N(n) + S(" slides: ") + N(m_after + 2) + S(" to ") + N(m_after + 1 + n));
        P.ui().setText(m_body, S("Added after slide ") + N(m_after + 1) + (notes && withNotes ? S(", with speaker notes") : OUString()) +
                                   S(". Use Undo here to take all ") + N(n) + S(" out again: Ctrl+Z takes their words but leaves the slides, empty."));
        P.ui().setText(m_meta, S("Layout: Title, Content · this presentation's own master"));
        show(Made);
    }

    void finish(const char *used)
    {
        if (m_answer) m_answer->used(used);
        m_answer.reset();
        show(Idle);
    }

    StateCard m_state;
    int m_ask = -1, m_lines = -1, m_countLabel = -1, m_eachLabel = -1, m_count = -1, m_each = -1, m_notes = -1, m_plan = -1, m_hint = -1;
    int m_card = -1, m_title = -1, m_body = -1, m_plain = -1, m_meta = -1, m_cardEnd = -1;
    int m_stop = -1, m_make = -1, m_again = -1, m_keep = -1, m_undo = -1, m_pictures = -1;
    Mode m_mode = Idle;
    std::shared_ptr<Answer> m_answer;
    std::vector<Slide> m_slides;
    std::vector<Reference<drawing::XDrawPage>> m_made;
    std::vector<Handed> handed() const { return {{"request", "Your lines", m_lineCount}, {"choice", "How many slides and points", 2}}; }

    OUString m_text, m_request;
    sal_Int64 m_lineCount = 0;
    int m_expected = 0, m_try = 0;
    sal_Int32 m_after = 0;
    double m_started = 0;
};
}

// The text boxes of a slide that have words, in order
std::vector<Reference<text::XTextRange>> boxes(const Reference<drawing::XDrawPage> &page)
{
    std::vector<Reference<text::XTextRange>> out;
    for (sal_Int32 i = 0; page.is() && i < page->getCount(); ++i) {
        Reference<text::XTextRange> t(page->getByIndex(i), UNO_QUERY);
        if (t.is() && !t->getString().trim().isEmpty()) out.push_back(t);
    }
    return out;
}

// ===================================================================================
// Rewrite the selected box
// ===================================================================================
struct BoxStyle
{
    const char *cmd, *button, *done;   // what each asks: rewriteInstruction (textops), one point per line
};
const BoxStyle kBoxStyles[] = {
    {"shorten", "Shorten", "Shortened"},
    {"plainer", "Plainer", "Made plainer"},
    {"friendlier", "Friendlier", "Made friendlier"},
    {"formal", "More formal", "Made more formal"},
    {"spelling", "Fix spelling", "Spelling fixed"},
};

// A box's lines stay lines: one point each, as many as it has
OUString boxLines(const OUString &orig)
{
    const sal_Int32 lines = 1 + sal_Int32(std::count(orig.getStr(), orig.getStr() + orig.getLength(), sal_Unicode('\n')));
    return lines > 1 ? S(" Keep one point per line: ") + N(lines) + S(" lines, as now.") : OUString();
}

class BoxSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_selected = u.label(OUString(), Ui::Muted);
        for (size_t i = 0; i < 5; ++i) {
            if (i != 0 && i != 3) u.sameRow(0);
            m_buttons[i] = u.button(S(kBoxStyles[i].button), S("style:") + S(kBoxStyles[i].cmd));
        }
        m_howLabel = u.label(S("Or say how"), Ui::Small);
        m_how = u.edit(2);
        m_rewrite = u.button(S("✦ Rewrite"), S("custom"), true);
        m_card = u.cardBegin(Ui::Ai);
        m_title = u.label(OUString(), Ui::CardTitle);
        m_before = u.label(OUString(), Ui::CardBody);
        m_after = u.label(OUString(), Ui::CardBody);
        m_facts = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_keep = u.button(S("✓ Keep"), S("keep"), true);
        u.sameRow(0);
        m_undo = u.button(S("Undo"), S("undo"));
        m_note = u.label(S("Impress has no change marks: the box shows the new words at once; Undo here (or Ctrl+Z) puts the old ones back."), Ui::Small);
        show(Idle);
        selectionChanged();
    }

    void shown() override
    {
        if (m_state.show(P.ui(), P.status(true), "box")) show(Blocked);
        else if (m_mode == Blocked) show(Idle);
        selectionChanged();
    }

    void selectionChanged() override
    {
        if (m_mode == Working || m_mode == Written) return;
        m_box = selectedBox();
        Ui &u = P.ui();
        if (!m_box.is()) u.setText(m_selected, S("Nothing selected: click a text box on the slide."));
        else u.setText(m_selected, S("Selected: a box with ") + grouped(countWords(m_box->getString())) + S(" words"));
        for (int b : m_buttons) u.setEnabled(b, m_box.is());
        u.setEnabled(m_rewrite, m_box.is());
        P.relayout();
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") shown();
            else P.openSettings();
        } else if (cmd.startsWith(S("style:"))) {
            const OUString c = cmd.copy(6);
            for (const BoxStyle &st : kBoxStyles)
                if (c.equalsAscii(st.cmd)) start(c, OUString(), S(st.done));
        } else if (cmd == "custom") {
            const OUString how = P.ui().text(m_how).trim();
            if (how.isEmpty()) P.ui().focus(m_how);
            else start(S("custom"), how, S("Rewritten"));
        } else if (cmd == "stop") {
            if (m_answer) m_answer->stop();
        } else if (cmd == "keep") {
            finish("kept");
        } else if (cmd == "undo") {
            Reference<document::XUndoManager> u = undoManager(P.model());
            if (u.is() && u->isUndoPossible() && u->getCurrentUndoActionTitle() == S("Professor: rewrite")) u->undo();
            finish("undone");
        }
    }

    bool run(const OUString &action) override
    {
        if (action != "box") return false;
        P.ui().focus(m_how);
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
        P.ui().setText(m_after, S("After: ") + cleanForDocument(m_text).replaceAll(S("\r"), S("\n")));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        const OUString cleaned = cleanForDocument(m_text).replaceAll(S("\r"), S("\n"));
        if (cleaned.isEmpty() || !m_box.is()) {
            failed(S("Nothing came back."));
            return;
        }
        // Checked first; asked once more if it's wrong, saying what was wrong
        const OUString problem = rewriteProblem(m_style, m_orig, cleaned, m_extra);
        if (!problem.isEmpty() && m_try == 0) {
            m_try = 1;
            if (m_answer) m_answer->used("tried again");
            const std::vector<Message> msgs{{"user", m_first}, {"assistant", m_text},
                                            {"user", rewriteRetry(m_style, m_orig, m_extra, problem) + boxLines(m_orig)}};
            m_text = OUString();
            m_answer = Answer::ask(P.ctx(), askLine(U8(S("rewrite-box:") + m_style).c_str(), "office-rewrite", handed(), msgs, 1), this);
            P.ui().setText(m_title, S("✦ Trying again: ") + problem);
            P.ui().setText(m_after, S("After: …"));
            P.relayout();
            return;
        }
        try {
            Reference<document::XUndoManager> u = undoManager(P.model());
            u->enterUndoContext(S("Professor: rewrite"));
            m_box->setString(cleaned);
            u->leaveUndoContext();
        } catch (const uno::Exception &e) {
            failed(S("It couldn't change the box: ") + e.Message);
            return;
        }
        Ui &ui = P.ui();
        ui.setText(m_title, S("✦ ") + m_doneWord + S(": ") + N(countWords(m_orig)) + S(" → ") + N(countWords(cleaned)) + S(" words · ") +
                                N(int(nowSeconds() - m_started + 0.5)) + S(" s") + (m_try > 0 ? S(" · second try") : OUString()));
        ui.setText(m_after, S("After: ") + cleaned);
        const FactCheck f = checkFacts(m_orig, cleaned, true);
        ui.setText(m_facts, problem.isEmpty() ? f.summary() : S("Check before you keep it: ") + problem + S(", on the second try too."));
        ui.setTone(m_card, f.clean() && problem.isEmpty() ? Ui::Ai : Ui::Warn);
        show(Written);
    }

    void answerFailed(const OUString &why) override { failed(why); }

private:
    enum Mode { Idle, Working, Written, Refused, Blocked };

    // The text box picked on the slide (the first, when several are)
    Reference<text::XTextRange> selectedBox()
    {
        Reference<view::XSelectionSupplier> sel(P.controller(), UNO_QUERY);
        if (!sel.is()) return nullptr;
        const Any a = sel->getSelection();
        Reference<container::XIndexAccess> shapes(a, UNO_QUERY);
        if (shapes.is()) {
            for (sal_Int32 i = 0; i < shapes->getCount(); ++i) {
                Reference<text::XTextRange> t(shapes->getByIndex(i), UNO_QUERY);
                if (t.is() && !t->getString().trim().isEmpty()) return t;
            }
            return nullptr;
        }
        Reference<text::XTextRange> t(a, UNO_QUERY);
        return t.is() && !t->getString().trim().isEmpty() ? t : nullptr;
    }

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        const bool form = m == Idle || m == Refused;
        u.setVisible(m_selected, m != Blocked);
        for (int b : m_buttons) u.setVisible(b, form);
        u.setVisible(m_howLabel, m_rewrite, form);
        u.setVisible(m_card, m_cardEnd, m == Working || m == Written || m == Refused);
        u.setVisible(m_facts, m == Written && !u.text(m_facts).isEmpty());
        u.setVisible(m_stop, m == Working);
        u.setVisible(m_keep, m == Written);
        u.setVisible(m_undo, m == Written);
        u.setVisible(m_note, m == Written);
        if (m != Written && m != Refused) u.setTone(m_card, Ui::Ai);
        P.relayout();
    }

    std::vector<Handed> handed() const { return {{"text", "The selected box", sal_Int64(countWords(m_orig))}, {"choice", U8(m_doneWord), 0}}; }

    void start(const OUString &style, const OUString &extra, const OUString &doneWord)
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "box")) {
            show(Blocked);
            return;
        }
        m_box = selectedBox();
        if (!m_box.is()) {
            selectionChanged();
            return;
        }
        m_orig = m_box->getString();
        m_style = style;
        m_extra = extra;
        m_doneWord = doneWord;
        m_text = OUString();
        m_try = 0;
        m_started = nowSeconds();
        if (m_answer) m_answer->cancel();
        m_first = rewriteInstruction(style, m_orig, extra) + boxLines(m_orig) + S("\n\n") + between("text", m_orig);
        m_answer = Answer::ask(P.ctx(), askLine(U8(S("rewrite-box:") + style).c_str(), "office-rewrite", handed(), {{"user", m_first}}), this);
        P.ui().setText(m_title, S("✦ ") + doneWord + S("…"));
        P.ui().setText(m_before, S("Before: ") + m_orig);
        P.ui().setText(m_after, S("After: …"));
        show(Working);
    }

    void failed(const OUString &why)
    {
        P.ui().setText(m_title, S("✦ It didn't rewrite this"));
        P.ui().setText(m_after, why + S("\nNothing on the slide changed."));
        P.ui().setTone(m_card, Ui::Bad);
        if (m_answer) m_answer->used("not written");
        m_answer.reset();
        show(Refused);
    }

    void finish(const char *used)
    {
        if (m_answer) m_answer->used(used);
        m_answer.reset();
        show(Idle);
        selectionChanged();
    }

    StateCard m_state;
    int m_selected = -1, m_buttons[5] = {-1, -1, -1, -1, -1}, m_howLabel = -1, m_how = -1, m_rewrite = -1;
    int m_card = -1, m_title = -1, m_before = -1, m_after = -1, m_facts = -1, m_cardEnd = -1, m_stop = -1, m_keep = -1, m_undo = -1, m_note = -1;
    Mode m_mode = Idle;
    std::shared_ptr<Answer> m_answer;
    Reference<text::XTextRange> m_box;
    OUString m_orig, m_text, m_doneWord, m_style, m_extra, m_first;
    int m_try = 0;
    double m_started = 0;
};

// ===================================================================================
// Ask about this presentation
// ===================================================================================
constexpr int kSlideWordsAtOnce = 4500;

class PresentationSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_offer = u.cardBegin(Ui::Ai);
        u.label(S("Hand the professor this whole presentation?"), Ui::CardTitle);
        u.label(S("Only the words on its slides go: not the pictures, speaker notes or the file's details."), Ui::CardBody);
        u.cardEnd();
        m_facts = u.label(OUString(), Ui::Body);
        m_thenLabel = u.label(S("Then"), Ui::Small);
        m_then = u.list({S("Summarise it"), S("List the dates and numbers"), S("Answer my question below")}, 0);
        m_hand = u.button(S("Hand it over"), S("hand"), true);
        m_offerEnd = m_hand;
        m_card = u.cardBegin(Ui::Ai);
        m_title = u.label(OUString(), Ui::CardTitle);
        m_body = u.label(OUString(), Ui::CardBody);
        m_model = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_copy = u.button(S("Copy"), S("copy"));
        u.sameRow(0);
        m_new = u.button(S("Start over"), S("new"));
        m_qLabel = u.label(S("Ask about the presentation"), Ui::Heading);
        m_question = u.edit(2);
        m_ask = u.button(S("Ask"), S("ask"), true);
        show(Offer);
    }

    void shown() override
    {
        if (m_state.show(P.ui(), P.status(true), "presentation")) {
            show(Blocked);
            return;
        }
        if (m_mode == Blocked || m_mode == Offer) {
            measure();
            show(Offer);
        }
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") shown();
            else P.openSettings();
        } else if (cmd == "hand") {
            hand(OUString());
        } else if (cmd == "stop") {
            if (m_answer) m_answer->stop();
        } else if (cmd == "copy") {
            copyText(P.ctx(), m_last);
            if (m_answer) m_answer->used("copied");
        } else if (cmd == "new") {
            if (m_answer) m_answer->cancel();
            m_answer.reset();
            m_history.clear();
            measure();
            show(Offer);
        } else if (cmd == "ask") {
            const OUString q = P.ui().text(m_question).trim();
            if (q.isEmpty()) {
                P.ui().focus(m_question);
                return;
            }
            P.ui().setText(m_question, OUString());
            if (m_history.empty()) hand(q);
            else {
                m_history.push_back({"user", q});
                ask(q, S("You: ") + q + S("\n\n"));
            }
        }
    }

    bool run(const OUString &action) override
    {
        if (action != "presentation") return false;
        measure();
        show(Offer);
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
        P.ui().setText(m_title, S("✦ ") + m_what + S(" · ") + N(int(nowSeconds() - m_started)) + S(" s"));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        m_last = m_text.trim();
        m_history.push_back({"assistant", m_last});
        P.ui().setText(m_title, S("✦ ") + m_what);
        P.ui().setText(m_body, m_prefix + m_last);
        P.ui().setText(m_model, S("Read ") + grouped(m_words) + S(" words in ") + N(int(nowSeconds() - m_started + 0.5)) + S(" s · ") + d["modelName"].str() +
                                    S(" · slide numbers point to where each point came from"));
        show(Answered);
    }

    void answerFailed(const OUString &why) override
    {
        P.ui().setText(m_title, S("✦ It couldn't answer"));
        P.ui().setText(m_body, why);
        P.ui().setTone(m_card, Ui::Bad);
        m_answer.reset();
        show(Answered);
    }

private:
    enum Mode { Offer, Reading, Answered, Blocked };

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        u.setVisible(m_offer, m_offerEnd, m == Offer);
        u.setVisible(m_card, m_cardEnd, m == Reading || m == Answered);
        u.setVisible(m_model, m == Answered);
        u.setVisible(m_stop, m == Reading);
        u.setVisible(m_copy, m == Answered && !m_last.isEmpty());
        u.setVisible(m_new, m == Answered);
        u.setVisible(m_qLabel, m_ask, m == Answered || m == Offer);
        if (m == Offer) u.setTone(m_card, Ui::Ai);
        P.relayout();
    }

    // "[slide N]" before each slide's words
    void measure()
    {
        Reference<drawing::XDrawPagesSupplier> dps(P.model(), UNO_QUERY);
        OUStringBuffer b;
        m_words = 0;
        m_slides = 0;
        if (dps.is()) {
            Reference<drawing::XDrawPages> pages = dps->getDrawPages();
            m_slides = pages->getCount();
            for (sal_Int32 i = 0; i < m_slides; ++i) {
                Reference<drawing::XDrawPage> page(pages->getByIndex(i), UNO_QUERY);
                b.append(S("[slide ") + N(i + 1) + S("]\n"));
                for (const Reference<text::XTextRange> &t : boxes(page)) {
                    const OUString w = t->getString();
                    m_words += countWords(w);
                    b.append(w + S("\n"));
                }
            }
        }
        m_textAll = b.makeStringAndClear();
        m_bytes = sal_Int64(U8(m_textAll).size());
        P.ui().setText(m_facts, S("Slides: ") + N(m_slides) + S("\nWords: ") + grouped(m_words) + S("\nSize of the text: ") + kb(m_bytes) +
                                    (m_words > kSlideWordsAtOnce ? S("\nToo long to read in one go: only the first ") + grouped(kSlideWordsAtOnce) + S(" words go") : OUString()));
    }

    void hand(const OUString &question)
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "presentation")) {
            show(Blocked);
            return;
        }
        measure();
        static const char *const asks[] = {"Summarise it in five points", "List the dates and numbers in it"};
        const int t = P.ui().selected(m_then);
        const OUString request = !question.isEmpty() ? question : t >= 0 && t < 2 ? S(asks[t]) : S("Summarise it in five points");
        m_what = !question.isEmpty() || t == 2 ? S("Answer") : S("Summary");
        OUString words = m_textAll;
        if (m_words > kSlideWordsAtOnce) {
            sal_Int32 n = 0, i = 0;
            bool in = false;
            for (; i < words.getLength() && n <= kSlideWordsAtOnce; ++i) {
                const bool w = words[i] != ' ' && words[i] != '\n';
                if (w && !in) ++n;
                in = w;
            }
            words = words.copy(0, i);
        }
        m_history.clear();
        m_history.push_back({"user", S("The presentation, its slides' words marked [slide N]:\n") + between("document", words) + S("\n\n") + request +
                                         (request.endsWith(S("?")) || request.endsWith(S(".")) ? OUString() : S("."))});
        ask(question.isEmpty() ? OUString() : question, question.isEmpty() ? OUString() : S("You: ") + question + S("\n\n"));
    }

    void ask(const OUString &question, const OUString &prefix)
    {
        m_text = OUString();
        m_prefix = prefix;
        m_started = nowSeconds();
        if (m_answer) m_answer->cancel();
        std::vector<Handed> handed{{"document", "The slides' words", m_bytes}};
        if (!question.isEmpty()) handed.push_back({"request", "Your question", question.getLength()});
        m_answer = Answer::ask(P.ctx(), askLine("presentation", "office-document", handed, m_history), this);
        P.ui().setText(m_title, S("✦ ") + m_what);
        P.ui().setText(m_body, m_prefix + S("Reading ") + grouped(m_words) + S(" words…"));
        show(Reading);
    }

    StateCard m_state;
    int m_offer = -1, m_facts = -1, m_thenLabel = -1, m_then = -1, m_hand = -1, m_offerEnd = -1;
    int m_card = -1, m_title = -1, m_body = -1, m_model = -1, m_cardEnd = -1, m_stop = -1, m_copy = -1, m_new = -1, m_qLabel = -1, m_question = -1, m_ask = -1;
    Mode m_mode = Offer;
    std::shared_ptr<Answer> m_answer;
    std::vector<Message> m_history;
    OUString m_textAll, m_text, m_last, m_prefix, m_what;
    int m_words = 0;
    sal_Int32 m_slides = 0;
    sal_Int64 m_bytes = 0;
    double m_started = 0;
};

std::unique_ptr<Section> makeSlidesSection(Panel &p) { return std::unique_ptr<Section>(new SlidesSection(p)); }
std::unique_ptr<Section> makeBoxSection(Panel &p) { return std::unique_ptr<Section>(new BoxSection(p)); }
std::unique_ptr<Section> makePresentationSection(Panel &p) { return std::unique_ptr<Section>(new PresentationSection(p)); }
}
